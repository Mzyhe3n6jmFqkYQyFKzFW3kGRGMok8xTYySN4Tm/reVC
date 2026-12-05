#include "common.h"
#include "crashdump.h"

#ifdef _WIN32

#define NOMINMAX
#include <windows.h>
#include <dbghelp.h>
#include <psapi.h>

static void
WriteStack(FILE *f, HANDLE process, CONTEXT *ctx)
{
	STACKFRAME64 frame;
	memset(&frame, 0, sizeof(frame));
	SymSetOptions(SYMOPT_UNDNAME | SYMOPT_LOAD_LINES | SYMOPT_DEFERRED_LOADS);
	SymInitialize(process, nil, TRUE);

#ifdef _M_X64
	DWORD machine = IMAGE_FILE_MACHINE_AMD64;
	frame.AddrPC.Offset = ctx->Rip;
	frame.AddrFrame.Offset = ctx->Rbp;
	frame.AddrStack.Offset = ctx->Rsp;
#else
	DWORD machine = IMAGE_FILE_MACHINE_I386;
	frame.AddrPC.Offset = ctx->Eip;
	frame.AddrFrame.Offset = ctx->Ebp;
	frame.AddrStack.Offset = ctx->Esp;
#endif
	frame.AddrPC.Mode = AddrModeFlat;
	frame.AddrFrame.Mode = AddrModeFlat;
	frame.AddrStack.Mode = AddrModeFlat;

	for (int i = 0; i < 48; i++) {
		if (!StackWalk64(machine, process, GetCurrentThread(), &frame, ctx, nil,
		                 SymFunctionTableAccess64, SymGetModuleBase64, nil))
			break;
		if (frame.AddrPC.Offset == 0)
			break;

		char symbol[260];
		symbol[0] = '\0';
		DWORD64 disp = 0;
		BYTE buf[sizeof(SYMBOL_INFO) + 260];
		SYMBOL_INFO *info = (SYMBOL_INFO*)buf;
		info->SizeOfStruct = sizeof(SYMBOL_INFO);
		info->MaxNameLen = 255;
		if (SymFromAddr(process, frame.AddrPC.Offset, &disp, info))
			sprintf(symbol, "%s+0x%llx", info->Name, (unsigned long long)disp);

		IMAGEHLP_LINE64 line;
		line.SizeOfStruct = sizeof(line);
		DWORD linedisp = 0;
		if (SymGetLineFromAddr64(process, frame.AddrPC.Offset, &linedisp, &line))
			fprintf(f, "#%02d 0x%016llx %s  (%s:%lu)\n", i,
			        (unsigned long long)frame.AddrPC.Offset, symbol, line.FileName, line.LineNumber);
		else
			fprintf(f, "#%02d 0x%016llx %s\n", i, (unsigned long long)frame.AddrPC.Offset, symbol);
	}
}

static bool s_inCrashHandler;

static void
EnsureDumpFolder(void)
{
	CreateDirectoryA(REVC_DUMP_DIR, nil);
}

// The game state is read inside a guard of its own: a crash can leave the pools
// or the player in a state that faults again, and the report must still be
// written.
static void
WriteGameState(FILE *f)
{
	__try {
		WriteGameStateForCrash(f);
	} __except(EXCEPTION_EXECUTE_HANDLER) {
		fprintf(f, "game: the state could not be read\n");
	}
}

static void
WriteDump(EXCEPTION_POINTERS *info, const char *reason)
{
	if (s_inCrashHandler)
		return;
	s_inCrashHandler = true;

	EnsureDumpFolder();

	SYSTEMTIME st;
	GetLocalTime(&st);
	char base[64];
	sprintf(base, "crash_%04d%02d%02d_%02d%02d%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);

	char path[128];

	CONTEXT ctx;
	if (info && info->ContextRecord)
		ctx = *info->ContextRecord;
	else
		RtlCaptureContext(&ctx);

	// minidump
	sprintf(path, "%s\\%s.dmp", REVC_DUMP_DIR, base);
	HANDLE hFile = CreateFileA(path, GENERIC_WRITE, 0, nil, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nil);
	if (hFile != INVALID_HANDLE_VALUE) {
		MINIDUMP_EXCEPTION_INFORMATION mei;
		mei.ThreadId = GetCurrentThreadId();
		mei.ExceptionPointers = info;
		mei.ClientPointers = FALSE;
		MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), hFile,
		                  (MINIDUMP_TYPE)(MiniDumpWithDataSegs | MiniDumpWithHandleData |
		                                  MiniDumpWithThreadInfo | MiniDumpWithIndirectlyReferencedMemory),
		                  info ? &mei : nil, nil, nil);
		CloseHandle(hFile);
	}

	// text log
	sprintf(path, "%s\\%s.txt", REVC_DUMP_DIR, base);
	FILE *f = fopen(path, "w");
	if (f) {
		fprintf(f, "reVC crash\nreason: %s\n", reason ? reason : "(none)");
		if (info && info->ExceptionRecord) {
			EXCEPTION_RECORD *e = info->ExceptionRecord;
			fprintf(f, "code: 0x%08x\naddress: 0x%016llx\nflags: 0x%08x\n",
			        (unsigned)e->ExceptionCode, (unsigned long long)e->ExceptionAddress, (unsigned)e->ExceptionFlags);
			if (e->ExceptionCode == EXCEPTION_ACCESS_VIOLATION)
				fprintf(f, "access: %s address 0x%llx\n",
				        e->ExceptionInformation[0] ? "write" : "read",
				        (unsigned long long)e->ExceptionInformation[1]);
			char modname[260];
			if (GetModuleFileNameA(nil, modname, sizeof(modname)))
				fprintf(f, "module: %s\n", modname);
			fprintf(f, "rva: 0x%llx\n",
			        (unsigned long long)((DWORD_PTR)e->ExceptionAddress - (DWORD_PTR)GetModuleHandleA(nil)));
		}
		fprintf(f, "\n");
		WriteGameState(f);
		fprintf(f, "\nstack:\n");
		WriteStack(f, GetCurrentProcess(), &ctx);
		fclose(f);
	}

	s_inCrashHandler = false;
}

static LONG WINAPI
CrashFilter(EXCEPTION_POINTERS *info)
{
	WriteDump(info, "unhandled exception");
	return EXCEPTION_EXECUTE_HANDLER;
}

void InstallCrashHandler(void)
{
	EnsureDumpFolder();
	SetUnhandledExceptionFilter(CrashFilter);
}

void SetupDiagnostics(void)
{
	CreateDirectoryA(REVC_LOG_DIR, nil);
	EnsureDumpFolder();

	// one log per run, named for when it started, so the file a crash report
	// points at is not overwritten by the next start
	SYSTEMTIME now;
	GetLocalTime(&now);
	char logPath[64];
	snprintf(logPath, sizeof(logPath), REVC_LOG_DIR "\\revc_%04d-%02d-%02d_%02d-%02d-%02d.log",
	         now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);

	// stdout gets the log, stderr is pointed at the same stream so the two
	// never fight over the file offset.
	if(freopen(logPath, "w", stdout))
		*stderr = *stdout;
	setvbuf(stdout, nil, _IONBF, 0);

	InstallCrashHandler();
}

void WriteCrashDumpNow(const char *reason)
{
	WriteDump(nil, reason);
}

void LogStack(const char *reason)
{
	CONTEXT ctx;
	RtlCaptureContext(&ctx);
	fprintf(stdout, "[DBG]: stack: %s\n", reason ? reason : "(none)");
	WriteGameState(stdout);
	WriteStack(stdout, GetCurrentProcess(), &ctx);
	fflush(stdout);
}

#else

void SetupDiagnostics(void) {}
void InstallCrashHandler(void) {}
void WriteCrashDumpNow(const char *reason) { (void)reason; }
void LogStack(const char *reason) { (void)reason; }

#endif
