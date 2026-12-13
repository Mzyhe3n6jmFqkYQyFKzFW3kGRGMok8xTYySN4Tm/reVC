// Proves the case-correction walk the engine uses for every read on a
// case-sensitive filesystem. It links the real unit, not a copy of it:
//
//   g++ -std=c++11 -I src/skel utils/pathcase_test.cpp src/skel/PathCase.cpp
//       -o pathcase_test
//   ./pathcase_test
//
// The walk is POSIX only (Windows folds case in the filesystem itself, and
// PathCase.cpp compiles to nothing there), so this is a POSIX test. It needs a
// case-sensitive filesystem to mean anything.

#include "PathCase.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int s_failures;

// Every directory a path names, the last one too.
static void MakeDirs(const char *path) {
  char buffer[512];
  snprintf(buffer, sizeof(buffer), "%s", path);
  for (char *p = buffer + 1; *p != '\0'; p++) {
    if (*p != '/')
      continue;
    *p = '\0';
    mkdir(buffer, 0777);
    *p = '/';
  }
  mkdir(buffer, 0777);
}

// The directories above a file, but not a directory where the file goes.
static void MakeParentDirs(const char *path) {
  char buffer[512];
  snprintf(buffer, sizeof(buffer), "%s", path);
  char *slash = strrchr(buffer, '/');
  if (slash == NULL)
    return;
  *slash = '\0';
  MakeDirs(buffer);
}

static void WriteFile(const char *path, const char *text) {
  MakeParentDirs(path);
  FILE *f = fopen(path, "wb");
  if (f == NULL) {
    perror(path);
    exit(1);
  }
  fputs(text, f);
  fclose(f);
}

// The contents of a file, as the test reads it back through the resolver.
static const char *ContentsOf(const char *path, char *buffer, size_t size) {
  buffer[0] = '\0';
  FILE *f = fopen(path, "rb");
  if (f == NULL)
    return buffer;
  size_t read = fread(buffer, 1, size - 1, f);
  buffer[read] = '\0';
  fclose(f);
  return buffer;
}

static void Expect(const char *what, const char *got, const char *expected) {
  bool ok = (got == NULL && expected == NULL) ||
            (got != NULL && expected != NULL && strcmp(got, expected) == 0);
  printf("%-46s %-24s %s\n", what, got != NULL ? got : "(nil)",
         ok ? "ok" : "FAIL");
  if (!ok) {
    printf("    expected %s\n", expected != NULL ? expected : "(nil)");
    s_failures++;
  }
}

static void ExpectTrue(const char *what, bool condition) {
  printf("%-46s %-24s %s\n", what, "", condition ? "ok" : "FAIL");
  if (!condition)
    s_failures++;
}

int main(void) {
  char root[] = "/tmp/pathcase-test-XXXXXX";
  if (mkdtemp(root) == NULL) {
    perror("mkdtemp");
    return 1;
  }

  // Two directories whose names differ only by case, each with a file of the
  // same name, is the whole point of the precedence rule.
  char path[512];

  snprintf(path, sizeof(path), "%s/data/gta_vc.dat", root);
  WriteFile(path, "lower");
  snprintf(path, sizeof(path), "%s/DATA/gta_vc.dat", root);
  WriteFile(path, "upper");
  // a mixed-case tree, the way a copy of a Windows install looks
  snprintf(path, sizeof(path), "%s/Models/Hud.TXD", root);
  WriteFile(path, "hud");
  snprintf(path, sizeof(path), "%s/ANIM/Mini/Ped.IFP", root);
  WriteFile(path, "ped");
  snprintf(path, sizeof(path), "%s/audio/music/wild.vb", root);
  WriteFile(path, "wild");
  snprintf(path, sizeof(path), "%s/assets", root);
  MakeDirs(path);

  // the walk starts in the current directory for a relative path
  if (chdir(root) != 0) {
    perror(root);
    return 1;
  }

  char *resolved;

  // exact spelling, and the same through backslashes the game's data uses
  resolved = PathCaseResolve("data/gta_vc.dat", ".", ".", false);
  Expect("exact lowercase path", resolved, "./data/gta_vc.dat");
  free(resolved);

  resolved = PathCaseResolve("AUDIO\\MUSIC\\WILD.VB", ".", ".", false);
  Expect("a backslashed game path resolves", resolved,
         "./audio/music/wild.vb");
  free(resolved);

  // lowercase wins over an exact uppercase twin: this is the rule
  ExpectTrue("the uppercase twin exists as well",
             access("DATA/gta_vc.dat", F_OK) == 0);
  resolved = PathCaseResolve("DATA\\gta_vc.dat", ".", ".", false);
  Expect("DATA\\gta_vc.dat resolves to data/", resolved, "./data/gta_vc.dat");
  if (resolved != NULL) {
    char buffer[32];
    Expect("and it is the lowercase file that opens",
           ContentsOf(resolved, buffer, sizeof(buffer)), "lower");
  }
  free(resolved);

  // a mixed-case tree that has only the one spelling
  resolved = PathCaseResolve("MODELS\\HUD.TXD", ".", ".", false);
  Expect("mixed case found when it is the only one", resolved,
         "./Models/Hud.TXD");
  free(resolved);

  resolved = PathCaseResolve("anim\\mini\\ped.ifp", ".", ".", false);
  Expect("every component is walked", resolved, "./ANIM/Mini/Ped.IFP");
  free(resolved);

  // nothing to resolve, nothing invented: a component no name matches keeps the
  // spelling it was asked for, after the components above it resolved
  resolved = PathCaseResolve("models/missing.txd", ".", ".", false);
  Expect("a missing file stays as asked", resolved, "./Models/missing.txd");
  ExpectTrue("and it does not appear on disk",
             resolved == NULL || access(resolved, F_OK) != 0);
  free(resolved);

  resolved = PathCaseResolve("NOPE\\nothing.txt", ".", ".", false);
  Expect("a missing directory stays as asked", resolved,
         "./NOPE/nothing.txt");
  free(resolved);

  resolved = PathCaseResolve("ASSETS\\", ".", ".", false);
  Expect("a trailing slash survives", resolved, "./assets/");
  free(resolved);

  resolved = PathCaseResolve("anim/mini/", ".", ".", false);
  Expect("a trailing slash on a corrected path", resolved, "./ANIM/Mini/");
  free(resolved);

  // same answer every run
  char *first = PathCaseResolve("DATA\\gta_vc.dat", ".", ".", false);
  char *second = PathCaseResolve("DATA\\gta_vc.dat", ".", ".", false);
  ExpectTrue("the answer does not depend on the run",
             first != NULL && second != NULL && strcmp(first, second) == 0);
  free(first);
  free(second);

  // a path that already resolves is left alone
  resolved = PathCaseResolve("data/gta_vc.dat", ".", ".", true);
  Expect("an already correct path is not copied", resolved, NULL);
  free(resolved);

  // an absolute path walks from the filesystem root
  snprintf(path, sizeof(path), "%s/DATA/gta_vc.dat", root);
  resolved = PathCaseResolve(path, "/", "", false);
  char expected[512];
  snprintf(expected, sizeof(expected), "%s/data/gta_vc.dat", root);
  Expect("an absolute path walks from /", resolved, expected);
  free(resolved);

  // and the lowercase file it landed on is the one the test wrote
  snprintf(path, sizeof(path), "%s/data/gta_vc.dat", root);
  char buffer[32];
  Expect("the lowercase copy holds the marker",
         ContentsOf(path, buffer, sizeof(buffer)), "lower");

  printf("\n%s: %d failure(s)\n", s_failures == 0 ? "PASS" : "FAIL",
         s_failures);
  return s_failures == 0 ? 0 : 1;
}
