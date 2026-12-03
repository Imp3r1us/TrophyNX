// Allocator over one growable range, see include/pool_alloc.h.
#include "pool_alloc.h"
#include <cstring>

namespace pool {

struct Pool::Hdr { size_t prev, size; };                    // size of the previous block; size of this one | USED
struct Pool::FreeBlk { Hdr h; FreeBlk* next; FreeBlk* prevF; };

static const size_t H = 16, MINB = 32, USED = 1;
// Block layout: [base .. base+len-16) holds blocks back to back, then a 16-byte end marker (size 0, used). A block's
// size is a multiple of 16 and >= 32, its user memory starts 16 bytes in. Two free blocks are never neighbours.

static inline size_t sz(const Pool::Hdr* b) { return b->size & ~(size_t)15; }
static inline bool isUsed(const Pool::Hdr* b) { return b->size & USED; }
static inline Pool::Hdr* nextOf(Pool::Hdr* b) { return (Pool::Hdr*)((char*)b + sz(b)); }
static inline Pool::Hdr* prevOf(Pool::Hdr* b) { return b->prev ? (Pool::Hdr*)((char*)b - b->prev) : nullptr; }
static inline size_t roundUp(size_t v, size_t a) { return (v + a - 1) & ~(a - 1); }
static inline int binOf(size_t s) {
    int k = 63 - __builtin_clzll((unsigned long long)s);
    return k < Pool::NBINS ? k : Pool::NBINS - 1;
}
static inline size_t needFor(size_t size) {
    size_t n = roundUp(size + H, 16);
    return n < MINB ? MINB : n;
}

void Pool::init(void* base, size_t len) {
    m_base = (char*)base;
    m_len = len;
    m_used = m_peak = 0;
    for (FreeBlk*& b : m_bins) b = nullptr;
    if (!len) return;
    Hdr* f = (Hdr*)m_base;
    f->prev = 0;
    f->size = len - H;
    Hdr* end = (Hdr*)(m_base + len - H);
    end->prev = len - H;
    end->size = USED;
    insert((FreeBlk*)f);
}

void Pool::insert(FreeBlk* b) {
    int k = binOf(sz(&b->h));
    b->prevF = nullptr;
    b->next = m_bins[k];
    if (m_bins[k]) m_bins[k]->prevF = b;
    m_bins[k] = b;
}

void Pool::remove(FreeBlk* b) {
    if (b->prevF) b->prevF->next = b->next;
    else m_bins[binOf(sz(&b->h))] = b->next;
    if (b->next) b->next->prevF = b->prevF;
}

Pool::Hdr* Pool::release(Hdr* b) {
    b->size = sz(b);
    Hdr* n = nextOf(b);
    if (!isUsed(n)) {
        remove((FreeBlk*)n);
        b->size += sz(n);
        nextOf(b)->prev = b->size;
    }
    Hdr* p = prevOf(b);
    if (p && !isUsed(p)) {
        remove((FreeBlk*)p);
        p->size += sz(b);
        nextOf(p)->prev = p->size;
        b = p;
    }
    insert((FreeBlk*)b);
    return b;
}

// b is used and counted in m_used: what is past `need` becomes a free block (if big enough to be one).
void Pool::split(Hdr* b, size_t need) {
    size_t s = sz(b);
    if (s - need < MINB) return;
    b->size = need | USED;
    Hdr* r = (Hdr*)((char*)b + need);
    r->prev = need;
    r->size = (s - need) | USED;
    nextOf(r)->prev = s - need;
    m_used -= s - need;
    release(r);
}

void* Pool::alloc(size_t size, size_t align) {
    if (!m_len || size > ((size_t)1 << 40)) return nullptr;
    if (align < 16) align = 16;
    const size_t need = needFor(size);
    Hdr* got = nullptr;
    size_t lead = 0;
    if (align == 16) {
        int k = binOf(need);
        for (FreeBlk* f = m_bins[k]; f; f = f->next)
            if (sz(&f->h) >= need) { got = &f->h; break; }
        for (int j = k + 1; !got && j < NBINS; j++)   // any block of a higher list is big enough
            if (m_bins[j]) got = &m_bins[j]->h;
    } else {   // rare (thread stacks, display buffers): the first block where an aligned piece fits
        for (int j = binOf(need); !got && j < NBINS; j++)
            for (FreeBlk* f = m_bins[j]; f; f = f->next) {
                uintptr_t pay = (uintptr_t)f + H, p = roundUp(pay, align);
                if (p != pay && p - pay < MINB) p = roundUp(pay + MINB, align);   // room for a free block before it
                size_t l = p - pay;
                if (l + need <= sz(&f->h)) { got = &f->h; lead = l; break; }
            }
    }
    if (!got) return nullptr;
    remove((FreeBlk*)got);
    if (lead) {   // the part before the aligned address stays a free block
        size_t s = sz(got);
        Hdr* nb = (Hdr*)((char*)got + lead);
        nb->prev = lead;
        nb->size = s - lead;
        nextOf(nb)->prev = s - lead;
        got->size = lead;
        insert((FreeBlk*)got);
        got = nb;
    }
    got->size |= USED;
    m_used += sz(got);
    split(got, need);
    if (m_used > m_peak) m_peak = m_used;
    return (char*)got + H;
}

void Pool::free(void* p) {
    Hdr* b = (Hdr*)((char*)p - H);
    m_used -= sz(b);
    release(b);
}

size_t Pool::usable(const void* p) const { return sz((const Hdr*)((const char*)p - H)) - H; }

void* Pool::resizeInPlace(void* p, size_t size) {
    if (size > ((size_t)1 << 40)) return nullptr;
    Hdr* b = (Hdr*)((char*)p - H);
    const size_t need = needFor(size), s = sz(b);
    if (need <= s) { split(b, need); return p; }
    Hdr* n = nextOf(b);
    if (isUsed(n) || s + sz(n) < need) return nullptr;
    size_t ns = sz(n);
    remove((FreeBlk*)n);
    b->size = (s + ns) | USED;
    nextOf(b)->prev = s + ns;
    m_used += ns;
    split(b, need);
    if (m_used > m_peak) m_peak = m_used;
    return p;
}

void Pool::grow(size_t newLen) {
    Hdr* end = (Hdr*)(m_base + m_len - H);   // the old end marker becomes the new block
    const size_t add = newLen - m_len;
    Hdr* ne = (Hdr*)(m_base + newLen - H);
    ne->prev = add;
    ne->size = USED;
    end->size = add | USED;
    m_len = newLen;
    release(end);   // never counted in m_used
}

size_t Pool::tailFree() const {
    if (!m_len) return 0;
    Hdr* last = prevOf((Hdr*)(m_base + m_len - H));
    return isUsed(last) ? 0 : sz(last) - H;
}

size_t Pool::shrinkable(size_t gran) const {
    if (!m_len) return 0;
    Hdr* last = prevOf((Hdr*)(m_base + m_len - H));
    if (isUsed(last)) return m_len;
    size_t start = (size_t)((char*)last - m_base);
    if (start == 0) return 0;   // nothing used at all
    size_t t = roundUp(start + H, gran);
    size_t rem = t - H - start;   // what would stay of the free block
    if (rem && rem < MINB) t += gran;
    return t < m_len ? t : m_len;
}

void Pool::shrink(size_t newLen) {
    if (newLen >= m_len) return;
    if (newLen == 0) { init(m_base, 0); return; }
    Hdr* last = prevOf((Hdr*)(m_base + m_len - H));
    size_t start = (size_t)((char*)last - m_base);
    remove((FreeBlk*)last);
    Hdr* ne = (Hdr*)(m_base + newLen - H);
    if (newLen - H == start) {
        ne->size = USED;   // ne == last: its prev stays
    } else {
        size_t r = newLen - H - start;
        last->size = r;
        ne->prev = r;
        ne->size = USED;
        insert((FreeBlk*)last);
    }
    m_len = newLen;
}

size_t Pool::largestFree() const {
    for (int j = NBINS - 1; j >= 0; j--) {
        if (!m_bins[j]) continue;
        size_t best = 0;
        for (FreeBlk* f = m_bins[j]; f; f = f->next) if (sz(&f->h) > best) best = sz(&f->h);
        return best - H;
    }
    return 0;
}

bool Pool::check(const char** why) const {
    const char* dummy;
    if (!why) why = &dummy;
    if (!m_len) return true;
    size_t off = 0, prevSize = 0, usedSum = 0, freeCount = 0;
    bool prevFree = false;
    while (true) {
        const Hdr* b = (const Hdr*)(m_base + off);
        if (b->prev != prevSize) { *why = "prev size mismatch"; return false; }
        if (off == m_len - H) {
            if (b->size != USED) { *why = "bad end marker"; return false; }
            break;
        }
        size_t s = sz(b);
        if (s < MINB || off + s > m_len - H) { *why = "bad block size"; return false; }
        if (isUsed(b)) usedSum += s;
        else {
            if (prevFree) { *why = "two free blocks side by side"; return false; }
            freeCount++;
        }
        prevFree = !isUsed(b);
        prevSize = s;
        off += s;
    }
    if (usedSum != m_used) { *why = "used byte count mismatch"; return false; }
    size_t listed = 0;
    for (int j = 0; j < NBINS; j++) {
        const FreeBlk* prev = nullptr;
        for (const FreeBlk* f = m_bins[j]; f; f = f->next) {
            if (isUsed(&f->h) || binOf(sz(&f->h)) != j || f->prevF != prev) { *why = "bad free list"; return false; }
            if ((const char*)f < m_base || (const char*)f >= m_base + m_len) { *why = "free block outside the pool"; return false; }
            prev = f;
            if (++listed > freeCount) { *why = "free list longer than the free blocks"; return false; }
        }
    }
    if (listed != freeCount) { *why = "free block missing from the lists"; return false; }
    return true;
}

}  // namespace pool
