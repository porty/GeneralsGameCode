#!/usr/bin/env python3
"""The simulation asks no C++ library for an order or a number the standard
leaves open (batch 53c).

    library_order.py BUILD
    library_order.py --self-test

std::sort, nth_element, partial_sort and the heaps leave elements that compare
equal in an order each library chooses, std::shuffle and the <random>
distributions give each library's own numbers, and qsort is the C library's:
used in the logic, a match between a Mac and a Linux machine parts there
(PartitionSolver's std::sort did). Lib/VC6Sort.h has VC6's std::sort;
std::stable_sort and list::sort are the same everywhere and not looked for.

The text looked at is what a native build compiles: every source and header of
both games' GameEngine, of Core's and of WWMath, WWLib and Lib, the shadow copy
where there is one, without comments and strings. ALLOWED names the client's
files, with the reason; an entry that no longer matches fails too.

Not seen: the order of a hash_map's elements (batch 53b's review read every
loop over one: the saves' only, and their readers go by the key).
"""
import os
import re
import sys

WORDS = re.compile(
    r'\b(?:std\s*::\s*|_STL\s*::\s*)?(sort|nth_element|partial_sort(?:_copy)?|partition|random_shuffle|shuffle|sample|'
    r'(?:make|push|pop|sort)_heap|priority_queue|qsort(?:_r|_b)?|random_device|default_random_engine|'
    r'(?:uniform_int|uniform_real|normal|bernoulli|binomial|poisson|exponential|discrete)_distribution)\s*[(<]')
# Calls by these names that are not the library's: a member (iter->sort, list.sort) or another class's.
MEMBER = re.compile(r'(?:\.|->|(?<!std)(?<!_STL)::)\s*$')
# Nor a declaration of something by such a name (a function's, a variable's): a type's name before it.
DECLARED = re.compile(r'(?:^|\W)(?!(?:return|else|do|and|or|not)\s)[A-Za-z_]\w*[\s*&]+$')
DIRECTORIES = ('Core/GameEngine/Source', 'Core/GameEngine/Include', 'Core/Libraries/Source/WWVegas/WWMath',
               'Core/Libraries/Source/WWVegas/WWLib', 'Core/Libraries/Source/Lib',
               'GeneralsMD/Code/GameEngine/Source', 'GeneralsMD/Code/GameEngine/Include',
               'Generals/Code/GameEngine/Source', 'Generals/Code/GameEngine/Include')
ALLOWED = {
    'Core/GameEngine/Source/GameClient/GameText.cpp': 'qsort of the string labels, looked up by bsearch: texts only',
    'Core/GameEngine/Source/Common/System/GameMemory.cpp': 'MEMORYPOOL_DEBUG: which filler byte fresh memory gets',
    'Core/Libraries/Source/WWVegas/WWLib/INDEX.h': 'qsort of an index by its IDs, one entry for each',
    'Core/Libraries/Source/Lib/Include/Lib/VC6Sort.h': "VC6's sort itself",
}


def stripped(text):
    """TEXT without comments, string and character literals."""
    return re.sub(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'',
                  lambda m: '\n' * m.group(0).count('\n') or ' ', text, flags=re.S)


def uses(text):
    """(line, name) of each use of one of WORDS in TEXT."""
    text = stripped(text)
    found = []
    for m in WORDS.finditer(text):
        qualified = re.match(r'(?:std|_STL)\s*::', m.group(0))
        before = text[max(0, m.start() - 60):m.start()]
        if not qualified and (MEMBER.search(before) or DECLARED.search(before)):
            continue
        found.append((text.count('\n', 0, m.start()) + 1, m.group(1)))
    return found


def self_test():
    cases = [('std::sort(a, b);', 1), ('std :: sort (a, b, c);', 1), ('using namespace std; sort(a, b);', 1),
             ('// std::sort(a, b)\n/* std::sort(a,\n b) */ x("std::sort(");', 0), ('iter->sort(order); names.sort();', 0),
             ('std::stable_sort(a, b);', 0), ('rts_vc6_stl::sort(a, b);', 0), ('rts_vc6_stl::sortAll(a, b);', 0),
             ('void SimpleObjectIterator::sort(IterOrderType o)', 0), ('void sort(int order);', 0), ('::qsort(a, 1, 2, f);', 0),
             ('qsort(a, 1, 2, f);', 1), ('std::priority_queue<int> q;', 1), ('std::uniform_int_distribution<int>(0, 1);', 1),
             ('std::nth_element(a, b, c);', 1), ('std::partition(a, b, c);', 1), ('partition.solve();', 0),
             ('PartitionSolver partition(units, spaces);', 0), ('return sort(a, b);', 1), ('else\n\tqsort(a, 1, 2, f);', 1),
             ('{ sort(a, b); }', 1), ('x = 2 * sample(a);', 1)]
    failed = 0
    for text, count in cases:
        if len(uses(text)) != count:
            print('library_order: FAIL: %d use(s), not %d, found in: %s' % (len(uses(text)), count, text))
            failed += 1
    print('library_order: self-test %s' % ('FAIL' if failed else 'PASS'))
    return 1 if failed else 0


def main():
    if sys.argv[1:] == ['--self-test']:
        return self_test()
    build = sys.argv[1]
    root = os.path.realpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
    shadows = {}
    with open(os.path.join(build, 'native_shadow', 'shadows.txt')) as f:
        for line in f:
            if line.strip():
                original, shadow, _ = line.rstrip('\n').split('|')
                shadows[os.path.realpath(original)] = shadow
    files = shadowed = failures = 0
    used = set()
    for directory in DIRECTORIES:
        for base, _, names in os.walk(os.path.join(root, directory)):
            for name in sorted(names):
                if not name.lower().endswith(('.cpp', '.c', '.h', '.hpp', '.inl')):
                    continue
                path = os.path.realpath(os.path.join(base, name))
                rel = os.path.relpath(path, root)
                compiled = shadows.get(path, path)
                files += 1
                shadowed += compiled != path
                with open(compiled, encoding='latin-1') as f:
                    found = uses(f.read())
                if found and rel in ALLOWED:
                    used.add(rel)
                elif found:
                    for line, word in found:
                        print('library_order: FAIL: %s:%d: %s: another order on another C++ library' % (rel, line, word))
                    failures += 1
    for rel in sorted(set(ALLOWED) - used):
        print('library_order: FAIL: %s is allowed, but uses none' % rel)
        failures += 1
    if files < 1500 or shadowed < 100:
        print('library_order: FAIL: only %d files, %d shadows read' % (files, shadowed))
        failures += 1
    print('library_order: %d files (%d of them native shadows): %s' % (files, shadowed, 'FAIL' if failures else 'PASS'))
    return 1 if failures else 0


sys.exit(main())
