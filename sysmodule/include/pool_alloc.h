/// @file pool_alloc.h
/// A small allocator over one range of memory that can grow and shrink at its end (see heap.cpp: the module's
/// fixed pool in .bss, and the heap region it only takes while a task needs it).
/// Boundary tags (16-byte header: size of the previous block, size of this one | used bit), free blocks in lists
/// by power of two, neighbours merged on free. Not thread safe: heap.cpp holds a lock around every call.
/// Nothing in here touches Switch services (host-tested in host/test/test_pool_alloc.cpp).
///
/// Plain struct with no constructor on purpose: the module's pools are set up by __libnx_initheap, which runs before
/// C++ constructors; a constructor would wipe them afterwards.
#pragma once
#include <cstddef>
#include <cstdint>

namespace pool {

struct Pool {
    /// [base, base + len): len a multiple of 16 and >= 64, or 0 (no memory yet). base 16-byte aligned.
    void init(void* base, size_t len);
    /// size bytes aligned to align (a power of two). nullptr when no free block fits.
    void* alloc(size_t size, size_t align);
    void free(void* p);
    /// Resizes in place (shrinks, or takes the free block right after). nullptr: it can't, p is unchanged.
    void* resizeInPlace(void* p, size_t size);
    size_t usable(const void* p) const;
    bool owns(const void* p) const { return m_len && (const char*)p >= m_base && (const char*)p < m_base + m_len; }

    /// The memory now goes up to base + newLen (newLen > length(), a multiple of 16).
    void grow(size_t newLen);
    /// Smallest length, a multiple of gran, the pool can be cut to (only a free block at the end can go).
    size_t shrinkable(size_t gran) const;
    /// Cuts the pool to newLen (from shrinkable()). The memory past it can then be given back.
    void shrink(size_t newLen);
    /// Free bytes in the block at the end of the pool (what grow() adds to), 0 if that block is used.
    size_t tailFree() const;

    size_t length() const { return m_len; }
    size_t used() const { return m_used; }                          // bytes of used blocks (headers included)
    size_t freeBytes() const { return m_len ? m_len - 16 - m_used : 0; }
    size_t largestFree() const;                                      ///< biggest single allocation that fits now
    size_t peak() const { return m_peak; }                          // most bytes used at once
    bool empty() const { return m_used == 0; }
    /// Walks every block: false + reason if the bookkeeping is broken (tests).
    bool check(const char** why) const;

    /// internal
    struct Hdr;
    struct FreeBlk;
    static const int NBINS = 48;
    char* m_base;
    size_t m_len, m_used, m_peak;
    FreeBlk* m_bins[NBINS];
    void insert(FreeBlk* b);
    void remove(FreeBlk* b);
    Hdr* release(Hdr* b);   ///< marks b free, merges it with free neighbours, lists it
    void split(Hdr* b, size_t need);
};

}  // namespace pool
