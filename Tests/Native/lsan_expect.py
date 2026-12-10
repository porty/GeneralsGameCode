"""lsan_expect.py: a command's LeakSanitizer suppressions, each expected
exactly (batch 39b; the review of batch 39: the menu-to-match campaign tests
suppress engine leaks (one since batch 46), and a further leak behind the same suppression
must not pass unseen).

    lsan_expect.py EXPECT SUPPRESSIONS -- COMMAND...

Runs COMMAND (its output passed through) with LSAN_OPTIONS as the test
environment gives it (print_suppressions=1: LeakSanitizer prints the
suppressions used at exit, each with its count and bytes). EXPECT holds
"TEMPLATE COUNT BYTES" lines (# comments): every template of SUPPRESSIONS
(the engine's file, "leak:TEMPLATE" lines) must be used exactly as EXPECT
says, and one EXPECT does not list must not be used. Other suppressions
(the GL stack's, appended to the same file) vary with the driver and are
not judged. EXPECT and SUPPRESSIONS "none": a build without LeakSanitizer,
nothing judged. The command's status is returned (77, a skip, before any
judging); a mismatch prints "lsan_expect.py: FAIL ..." and returns 1. Its
own test: lsan_expect_selftest.py.
"""
import re
import subprocess
import sys

args = sys.argv[1:]
if len(args) < 4 or args[2] != '--':
    print('usage: lsan_expect.py EXPECT SUPPRESSIONS -- COMMAND...')
    sys.exit(2)
expect_path, supp_path, command = args[0], args[1], args[3:]

proc = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
lines = []
for raw in proc.stdout:
    sys.stdout.buffer.write(raw)
    sys.stdout.buffer.flush()
    lines.append(raw.decode('utf-8', 'replace').rstrip('\n'))
status = proc.wait()
if expect_path == 'none':
    sys.exit(status)
# A skip (77: no retail data, no bwrap, no GL) ran nothing to judge: the
# status stays the skip (batch 39c, the review of 39b: the missing leak
# report turned it into a failure, defeating the test's SKIP_RETURN_CODE).
if status == 77:
    print('lsan_expect.py: the command skipped (77); nothing to judge')
    sys.exit(77)

judged = []
with open(supp_path) as f:
    for line in f:
        m = re.match(r'^leak:(\S+)', line.strip())
        if m:
            judged.append(m.group(1))
expected = {}
with open(expect_path) as f:
    for line in f:
        line = line.split('#', 1)[0].strip()
        if line:
            template, count, size = line.split()
            expected[template] = (int(count), int(size))

# LeakSanitizer's table: "Suppressions used:", "  count      bytes template",
# then "COUNT BYTES TEMPLATE" lines up to a line of dashes. One per process
# that LeakSanitizer checked at its exit (the driver's and the engine's own,
# a child's): the tables are summed per template (batch 39c: a second table
# replaced the first).
used = {}
in_table = False
for line in lines:
    if line.strip() == 'Suppressions used:':
        in_table = True
        continue
    if in_table:
        m = re.match(r'^\s*(\d+)\s+(\d+)\s+(\S+)\s*$', line)
        if m:
            count, size = used.get(m.group(3), (0, 0))
            used[m.group(3)] = (count + int(m.group(1)), size + int(m.group(2)))
        elif line.strip().startswith('count'):
            continue
        else:
            in_table = False

fail = False
for template in judged:
    want = expected.get(template)
    got = used.get(template)
    if want != got:
        print('lsan_expect.py: FAIL the suppression %s: expected %s, LeakSanitizer reported %s'
              % (template, 'count %d, %d bytes' % want if want else 'unused', 'count %d, %d bytes' % got if got else 'unused'))
        fail = True
    else:
        print('lsan_expect.py: ok   the suppression %s: %s' % (template, 'count %d, %d bytes' % got if got else 'unused, as expected'))
for template in expected:
    if template not in judged:
        print('lsan_expect.py: FAIL %s is expected but not in %s' % (template, supp_path))
        fail = True
if fail:
    sys.exit(1)
sys.exit(status)
