"""Extract the unchanged production definitions, avoiding PreRTS dependencies."""
import pathlib, sys, subprocess
root = pathlib.Path(__file__).resolve().parents[2]
out = []
for name, cls in [('Xfer','Xfer'),('XferSave','XferSave'),('XferLoad','XferLoad'),('XferCRC','XferDeepCRC')]:
    path = 'Core/GameEngine/Source/Common/System/'+name+'.cpp'
    source = subprocess.check_output(['git', '-C', str(root), 'show', sys.argv[2]+':'+path], text=True) if len(sys.argv)>2 else (root / path).read_text()
    start = source.index('void '+cls+'::xferUnicodeString(')
    brace = source.index('{', start)
    depth = 1
    end = brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    out.append(source[start:end])
pathlib.Path(sys.argv[1]).write_text('\n'.join(out))
