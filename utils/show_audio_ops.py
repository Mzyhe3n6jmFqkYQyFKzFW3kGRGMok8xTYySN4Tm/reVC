import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import scm2lua as s

if len(sys.argv) < 2:
    sys.exit("usage: show_audio_ops.py <main.scm>")
data = open(sys.argv[1], 'rb').read()
h = s.read_header(data)
ops = s.load_opcodes()

def show(start, end):
    for c in s.decode(data, start, end, ops):
        info = c['info']
        if info and info.name in ('HAS_MISSION_AUDIO_FINISHED', 'HAS_MISSION_AUDIO_LOADED',
                                  'PLAY_MISSION_AUDIO', 'LOAD_MISSION_AUDIO', 'WAIT'):
            raw = data[c['offset']:c['offset'] + 2]
            print(c['offset'], raw.hex(' '), info.name, 'negate=%d' % c['negate'], c['args'][:2])

print('--- intro section 235182')
show(235182, 249713)
