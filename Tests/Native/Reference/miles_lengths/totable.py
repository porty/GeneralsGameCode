# totable.py LENGTHS.tsv FILESDIR: milesprobe's output as the table
# native_retail_audio_test reads: "path<TAB>bytes<TAB>ms", the path as the
# engine names the file (lower case, backslashes, from "data\"), one line per
# distinct (path, size), sorted. Files whose stream Miles could not open are
# left out.
import os,sys
rows=set()
filesdir=os.path.realpath(sys.argv[2])
for line in open(sys.argv[1]):
    if line.startswith('#'): continue
    winpath,total,_=line.rstrip('\n').split('\t')
    if int(total) < 0: continue
    unix=winpath[2:].replace('\\','/')
    rel=os.path.relpath(unix,filesdir).split('/',1)[1]	# drop the archive's folder
    rows.add((rel.replace('/','\\').lower(),os.path.getsize(unix),int(total)))
for r in sorted(rows): print('%s\t%d\t%d'%r)
