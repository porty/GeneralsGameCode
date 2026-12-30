// review53b: std::sort as STLport 4.5.3 has it (stl/_algo.c, stl/_heap.c; the VC6 build's library), written out
// so that every C++ library gives the order VC6 gives when elements compare equal. A probe for the review, not
// part of the port: sort_port.cpp compares it with the VC6 build's own std::sort.
//
// The algorithm is STLport's: introsort with the median of first, middle and last as the pivot (by value),
// SGI's unguarded partition, runs of 16 or fewer left to one final insertion sort, heapsort below the depth
// limit of 2 * floor(log2(n)).
//
// Copyright (c) 1994 Hewlett-Packard Company
// Copyright (c) 1996,1997 Silicon Graphics Computer Systems, Inc.
// Copyright (c) 1997 Moscow Center for SPARC Technology
// Copyright (c) 1999 Boris Fomitchev
// Permission to use or copy this software for any purpose is hereby granted without fee, provided the above
// notices are retained on all copies. Permission to modify the code and to distribute modified code is granted,
// provided the above notices are retained, and a notice that the code was modified is included with the above
// copyright notice. (Modified: one value type per call, plain loops for the library's helper calls.)
#pragma once

#include <stddef.h>

namespace rts_stlport
{
enum { Threshold = 16 };

extern int heapSorts; // (the probe's: how often the depth limit was reached)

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
	++heapSorts;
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
} // namespace rts_stlport
