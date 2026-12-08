import glob
import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEBUG = os.path.join(ROOT, 'src', 'control', 'ScriptDebug.cpp')

regs = {}
for m in re.finditer(r'REGISTER_COMMAND\((COMMAND_[A-Z0-9_]+),\s*INPUT_ARGUMENTS\(([^)]*)\),\s*OUTPUT_ARGUMENTS\(([^)]*)\)', open(DEBUG, encoding='utf-8').read()):
    name = m.group(1)[len('COMMAND_'):]
    ins = [x.strip() for x in m.group(2).split(',') if x.strip()]
    regs[name] = ins

problems = []
for path in glob.glob(os.path.join(ROOT, 'src', 'control', 'Script*.cpp')):
    src = open(path, encoding='utf-8', errors='ignore').read()
    for m in re.finditer(r'case (COMMAND_[A-Z0-9_]+):(.*?)(?=\n\tcase |\n\tdefault)', src, re.S):
        name = m.group(1)[len('COMMAND_'):]
        body = m.group(2)
        ins = regs.get(name)
        if ins is None:
            continue
        for i in sorted(set(int(x) for x in re.findall(r'\*\(float\*\)&ScriptParams\[(\d+)\]', body))):
            if i < len(ins) and ins[i] != 'ARGTYPE_FLOAT':
                problems.append((name, i, ins[i], os.path.basename(path)))

print('%d places read float bits from an argument the table does not call float:' % len(problems))
for name, i, arg, path in sorted(problems):
    print('  %-46s arg %d is %-18s (%s)' % (name, i, arg, path))
