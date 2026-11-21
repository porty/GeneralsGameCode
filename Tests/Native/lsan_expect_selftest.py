"""lsan_expect_selftest.py: lsan_expect.py against synthetic command output
(batch 39c, the review of 39b).

    lsan_expect_selftest.py LSAN_EXPECT_PY SCRATCH_DIR [SH]

- skip: the command exits 77 and prints no table: 77 stays 77 (39b: 1, the
  expected counts "unused").
- two tables: one per process checked at exit, summed per template: an
  expectation of their sum passes (39b: the second table replaced the
  first, so it failed), an expectation of either table alone fails.
- one table: exact counts pass, another count fails, a template expected
  but unused fails, an unexpected template of the file fails; the GL
  stack's templates (not in the file) are not judged.
- the command's own failure (3) stays 3 when the counts hold.
"""
import os
import subprocess
import sys

if len(sys.argv) < 3:
    print('usage: lsan_expect_selftest.py LSAN_EXPECT_PY SCRATCH_DIR [SH]')
    sys.exit(2)
tool, scratch = sys.argv[1], sys.argv[2]
sh = sys.argv[3] if len(sys.argv) > 3 else '/bin/sh'
os.makedirs(scratch, exist_ok=True)
supp = os.path.join(scratch, 'engine.supp')
with open(supp, 'w') as f:
    f.write('# synthetic\nleak:AIStateMachine::setGoalTeam\nleak:W3DShroud::init\n')


def table(rows):
    text = '-----------------------------------------------------\\nSuppressions used:\\n  count      bytes template\\n'
    for count, size, template in rows:
        text += '%7d %10d %s\\n' % (count, size, template)
    return text + '-----------------------------------------------------\\n'


failures = 0


def case(name, expect_lines, output, exit_code, want_status, want_text=None):
    global failures
    expect = os.path.join(scratch, name + '.expect')
    with open(expect, 'w') as f:
        f.write('# %s\n' % name + ''.join(l + '\n' for l in expect_lines))
    script = "printf '%%b' '%s'; exit %d" % (output.replace("'", "'\\''"), exit_code)
    p = subprocess.run([sys.executable, '-I', tool, expect, supp, '--', sh, '-c', script], capture_output=True, text=True)
    ok = p.returncode == want_status and (want_text is None or want_text in p.stdout)
    print('%s %s: status %d (want %d)%s' % ('ok  ' if ok else 'FAIL', name, p.returncode, want_status,
                                            '' if want_text is None else ', says "%s": %s' % (want_text, want_text in p.stdout)))
    if not ok:
        failures += 1
        print('  output:\n' + '\n'.join('  | ' + l for l in p.stdout.splitlines()))


both = ['AIStateMachine::setGoalTeam 36 1440', 'W3DShroud::init 1 15000']
gl = (4, 512, 'libGLX_mesa.so')
case('skip', both, 'retail: no retail generals data; skipped\\n', 77, 77)
case('two-tables-summed', both,
     table([(18, 720, 'AIStateMachine::setGoalTeam'), gl]) + table([(18, 720, 'AIStateMachine::setGoalTeam'), (1, 15000, 'W3DShroud::init')]),
     0, 0, 'ok   the suppression AIStateMachine::setGoalTeam: count 36, 1440 bytes')
case('two-tables-first-alone', ['AIStateMachine::setGoalTeam 18 720', 'W3DShroud::init 1 15000'],
     table([(18, 720, 'AIStateMachine::setGoalTeam')]) + table([(18, 720, 'AIStateMachine::setGoalTeam'), (1, 15000, 'W3DShroud::init')]),
     0, 1, 'lsan_expect.py: FAIL the suppression AIStateMachine::setGoalTeam')
case('two-tables-second-alone', ['AIStateMachine::setGoalTeam 18 720', 'W3DShroud::init 1 15000'],
     table([(18, 720, 'AIStateMachine::setGoalTeam'), (1, 15000, 'W3DShroud::init')]) + table([(18, 720, 'AIStateMachine::setGoalTeam')]),
     0, 1, 'lsan_expect.py: FAIL the suppression')
case('one-table-exact', both, table([(36, 1440, 'AIStateMachine::setGoalTeam'), (1, 15000, 'W3DShroud::init'), gl]), 0, 0)
case('one-table-other-count', both, table([(37, 1480, 'AIStateMachine::setGoalTeam'), (1, 15000, 'W3DShroud::init')]), 0, 1,
     'lsan_expect.py: FAIL the suppression AIStateMachine::setGoalTeam')
case('expected-unused', both, table([(36, 1440, 'AIStateMachine::setGoalTeam')]), 0, 1, 'lsan_expect.py: FAIL the suppression W3DShroud::init')
case('unexpected-used', ['AIStateMachine::setGoalTeam 36 1440'],
     table([(36, 1440, 'AIStateMachine::setGoalTeam'), (1, 15000, 'W3DShroud::init')]), 0, 1, 'lsan_expect.py: FAIL the suppression W3DShroud::init')
case('command-failed', both, table([(36, 1440, 'AIStateMachine::setGoalTeam'), (1, 15000, 'W3DShroud::init')]), 3, 3)
print('lsan_expect_selftest.py: %s (%d failure(s))' % ('PASS' if failures == 0 else 'FAIL', failures))
sys.exit(0 if failures == 0 else 1)
