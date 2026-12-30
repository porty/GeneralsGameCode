/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2026 TheSuperHackers
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// Native builds: std::sort as the VC6 build has it, STLport 4.5.3's (batch 53c).
// std::sort may leave elements that compare equal in any order, and each C++
// library has its own from 17 elements up: libstdc++, libc++ and STLport all
// differ, and so would a match between their machines wherever the simulation
// then acts on the order (PartitionSolver: which unit boards which transport).
// This is STLport's algorithm (stl/_algo.c, stl/_heap.c) step for step: introsort
// with the median of first, middle and last as the pivot, by value; SGI's
// unguarded partition; runs of 16 or fewer left to one final insertion sort;
// heapsort below a depth of 2 * floor(log2(n)). native_vc6_sort holds the order
// to the one the VC6 build's own std::sort gave under Wine, and
// native_no_library_order keeps the library's out of the simulation.
//
// STLport's notice (stl/_algo.c, stl/_heap.h):
// Copyright (c) 1994 Hewlett-Packard Company
// Copyright (c) 1996,1997 Silicon Graphics Computer Systems, Inc.
// Copyright (c) 1997 Moscow Center for SPARC Technology
// Copyright (c) 1999 Boris Fomitchev
// This material is provided "as is", with absolutely no warranty expressed or
// implied. Any use is at your own risk.
// Permission to use or copy this software for any purpose is hereby granted
// without fee, provided the above notices are retained on all copies.
// Permission to modify the code and to distribute modified code is granted,
// provided the above notices are retained, and a notice that the code was
// modified is included with the above copyright notice.
// Modified: one value type, plain loops for the library's helper calls.

#pragma once

#include <stddef.h>

namespace rts_vc6_stl
{
enum { Threshold = 16 };

template <class T, class Compare> const T &median(const T &a, const T &b, const T &c, Compare comp)
{
	if (comp(a, b))
		if (comp(b, c))
			return b;
		else if (comp(a, c))
			return c;
		else
			return a;
	else if (comp(a, c))
		return a;
	else if (comp(b, c))
		return c;
	else
		return b;
}

template <class T, class Compare> T *unguardedPartition(T *first, T *last, T pivot, Compare comp)
{
	for (;;)
	{
		while (comp(*first, pivot))
			++first;
		--last;
		while (comp(pivot, *last))
			--last;
		if (!(first < last))
			return first;
		T t = *first; *first = *last; *last = t;
		++first;
	}
}

template <class T, class Compare> void unguardedLinearInsert(T *last, T val, Compare comp)
{
	T *next = last;
	--next;
	while (comp(val, *next))
	{
		*last = *next;
		last = next;
		--next;
	}
	*last = val;
}

template <class T, class Compare> void linearInsert(T *first, T *last, T val, Compare comp)
{
	if (comp(val, *first))
	{
		for (T *p = last; p != first; --p) // copy_backward(first, last, last + 1)
			*p = *(p - 1);
		*first = val;
	}
	else
		unguardedLinearInsert(last, val, comp);
}

template <class T, class Compare> void insertionSort(T *first, T *last, Compare comp)
{
	if (first == last)
		return;
	for (T *i = first + 1; i != last; ++i)
		linearInsert(first, i, T(*i), comp);
}

template <class T, class Compare> void finalInsertionSort(T *first, T *last, Compare comp)
{
	if (last - first > Threshold)
	{
		insertionSort(first, first + Threshold, comp);
		for (T *i = first + Threshold; i != last; ++i)
			unguardedLinearInsert(i, T(*i), comp);
	}
	else
		insertionSort(first, last, comp);
}

template <class T, class Compare> void pushHeap(T *first, ptrdiff_t hole, ptrdiff_t top, T val, Compare comp)
{
	ptrdiff_t parent = (hole - 1) / 2;
	while (hole > top && comp(first[parent], val))
	{
		first[hole] = first[parent];
		hole = parent;
		parent = (hole - 1) / 2;
	}
	first[hole] = val;
}

template <class T, class Compare> void adjustHeap(T *first, ptrdiff_t hole, ptrdiff_t len, T val, Compare comp)
{
	const ptrdiff_t top = hole;
	ptrdiff_t second = 2 * hole + 2;
	while (second < len)
	{
		if (comp(first[second], first[second - 1]))
			--second;
		first[hole] = first[second];
		hole = second;
		second = 2 * (second + 1);
	}
	if (second == len)
	{
		first[hole] = first[second - 1];
		hole = second - 1;
	}
	pushHeap(first, hole, top, val, comp);
}

template <class T, class Compare> void heapSort(T *first, T *last, Compare comp) // partial_sort(first, last, last)
{
	const ptrdiff_t len = last - first;
	if (len >= 2)
		for (ptrdiff_t parent = (len - 2) / 2;; --parent)
		{
			adjustHeap(first, parent, len, T(first[parent]), comp);
			if (parent == 0)
				break;
		}
	while (last - first > 1) // sort_heap: pop_heap(first, last--)
	{
		T val = *(last - 1);
		*(last - 1) = *first;
		adjustHeap(first, (ptrdiff_t)0, (last - 1) - first, val, comp);
		--last;
	}
}

template <class T, class Compare> void introsortLoop(T *first, T *last, ptrdiff_t depthLimit, Compare comp)
{
	while (last - first > Threshold)
	{
		if (depthLimit == 0)
		{
			heapSort(first, last, comp);
			return;
		}
		--depthLimit;
		T *cut = unguardedPartition(first, last, T(median(*first, *(first + (last - first) / 2), *(last - 1), comp)), comp);
		introsortLoop(cut, last, depthLimit, comp);
		last = cut;
	}
}

// [first, last) in the order VC6's std::sort leaves it, equal elements too.
template <class T, class Compare> void sort(T *first, T *last, Compare comp)
{
	if (first == last)
		return;
	ptrdiff_t lg = 0;
	for (ptrdiff_t n = last - first; n != 1; n >>= 1)
		++lg;
	introsortLoop(first, last, lg * 2, comp);
	finalInsertionSort(first, last, comp);
}
// A whole vector of any library (its elements lie one after the other).
template <class Vector, class Compare> void sortAll(Vector &v, Compare comp)
{
	if (!v.empty())
		sort(&v[0], &v[0] + v.size(), comp);
}
} // namespace rts_vc6_stl
