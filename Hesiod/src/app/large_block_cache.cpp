/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */

// Large blocks of memory are kept when they are freed, and given again.
//
// On Windows the heap takes each block of about 1 MB or more from the system,
// and gives it back to the system when it is freed. The system maps the pages
// of such a block one after the other, the first time each of them is written.
// For the arrays of a heightmap this costs several times more than a simple
// operation on their values. Measured with a std::vector<float> which is
// created, filled by one std::transform and destroyed:
//
//   2048 x 2048 values, one thread      5.3 ms    1.4 ms when the block is kept
//    640 x  640 values, one thread      0.42 ms   0.05 ms
//    512 x  512 values, 16 threads      0.83 ms   0.04 ms
//    384 x  384 values (below 1 MB)     0.02 ms   0.02 ms
//
// The algorithms create such arrays all the time (each operation between two
// arrays returns a new one), and at high resolutions the tiles of the
// heightmaps, which are computed by several threads at once, are above this
// size too.
//
// The global allocation functions are replaced here: a large block which is
// freed with its size (what the containers of the standard library do) is
// kept, and is given to the next allocation of the same size. The memory which
// is kept is bounded, and the blocks which were not asked again for some time
// are given back (a timer of the system looks at them every few seconds, so
// that nothing stays when the application is idle).
//
// The arrays allocated with new[] are left as they were: they may be created
// without being initialized, and code which reads them before writing them
// would get the values of an older array instead of the zeros of new pages.
//
// The environment variable HESIOD_LARGE_BLOCK_CACHE_MB sets the amount of
// memory which may be kept, in MB (0: nothing is kept, as without this file).

#ifdef _WIN32

#include <cstdlib>
#include <malloc.h>
#include <new>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace
{

// smaller blocks are served by the heap itself, which keeps their memory
constexpr size_t min_block_size = 960 * 1024;

// blocks kept at most, for how long when they are not asked again, and how
// often this is checked
constexpr int       max_blocks = 256;
constexpr ULONGLONG max_age_ms = 30000;
constexpr DWORD     trim_period_ms = 10000;

struct Block
{
  void     *ptr;
  size_t    size;
  ULONGLONG tick;     // when it was freed
  ULONGLONG sequence; // order in which the blocks were freed
};

// Everything here is initialized at compile time: memory is allocated before
// the dynamic initialization of this file.
SRWLOCK   lock = SRWLOCK_INIT;
Block     blocks[max_blocks];
int       block_count = 0;
size_t    kept_bytes = 0;
size_t    kept_bytes_max = 0;
ULONGLONG sequence = 0;
bool      configured = false;
bool      timer_started = false;

// lock held
void configure()
{
  configured = true;

  // a part of the memory of the machine, between 256 MB and 4 GB. At 4096 x
  // 4096 an array takes 64 MB and some nodes hold many of them: with 1 GB at
  // most, TextureQuiltingShuffle took 2.72 s instead of 2.22 s and
  // TerrainTexture 1.29 s instead of 1.01 s (64 GB of memory).
  MEMORYSTATUSEX status;
  status.dwLength = sizeof(status);

  unsigned long long megabytes = 512;

  if (GlobalMemoryStatusEx(&status))
  {
    megabytes = status.ullTotalPhys / (16ull * 1024 * 1024);

    if (megabytes < 256)
      megabytes = 256;
    if (megabytes > 4096)
      megabytes = 4096;
  }

  char        text[32];
  const DWORD length = GetEnvironmentVariableA("HESIOD_LARGE_BLOCK_CACHE_MB",
                                               text,
                                               sizeof(text));

  if (length > 0 && length < sizeof(text))
  {
    unsigned long long value = 0;
    bool               valid = true;

    for (DWORD k = 0; k < length; k++)
    {
      if (text[k] < '0' || text[k] > '9')
      {
        valid = false;
        break;
      }
      value = 10 * value + (unsigned long long)(text[k] - '0');
    }

    if (valid)
      megabytes = (value > 65536) ? 65536 : value;
  }

  kept_bytes_max = (size_t)megabytes * 1024 * 1024;
}

// lock held
void *remove_block(int k)
{
  void *ptr = blocks[k].ptr;

  kept_bytes -= blocks[k].size;
  blocks[k] = blocks[--block_count];

  return ptr;
}

// lock held: takes out the blocks which were not asked again ('dropped' has
// room for max_blocks pointers)
void remove_old_blocks(ULONGLONG now, void **dropped, int &n_dropped)
{
  for (int k = 0; k < block_count;)
  {
    if (now - blocks[k].tick > max_age_ms)
      dropped[n_dropped++] = remove_block(k);
    else
      k++;
  }
}

// called by the system every trim_period_ms
VOID CALLBACK trim_blocks(PVOID, BOOLEAN)
{
  void *dropped[max_blocks];
  int   n_dropped = 0;

  const ULONGLONG now = GetTickCount64();

  AcquireSRWLockExclusive(&lock);
  remove_old_blocks(now, dropped, n_dropped);
  ReleaseSRWLockExclusive(&lock);

  for (int k = 0; k < n_dropped; k++)
    std::free(dropped[k]);
}

// Returns a block of this size which was kept (the one freed last, which has
// the best chances to be in the caches of the processor), nullptr if there is
// none.
void *take_block(size_t size)
{
  void *ptr = nullptr;

  AcquireSRWLockExclusive(&lock);

  int best = -1;

  for (int k = 0; k < block_count; k++)
    if (blocks[k].size == size &&
        (best < 0 || blocks[k].sequence > blocks[best].sequence))
      best = k;

  if (best >= 0)
    ptr = remove_block(best);

  ReleaseSRWLockExclusive(&lock);

  return ptr;
}

// Keeps a block which is freed. Returns false if it is not kept (the caller
// frees it).
bool keep_block(void *ptr, size_t size)
{
  void *dropped[max_blocks];
  int   n_dropped = 0;
  bool  kept = false;
  bool  start_timer = false;

  const ULONGLONG now = GetTickCount64();

  AcquireSRWLockExclusive(&lock);

  if (!configured)
    configure();

  if (size <= kept_bytes_max)
  {
    remove_old_blocks(now, dropped, n_dropped);

    // room for this one: the blocks freed first leave first
    while (block_count == max_blocks || kept_bytes + size > kept_bytes_max)
    {
      int oldest = 0;

      for (int k = 1; k < block_count; k++)
        if (blocks[k].sequence < blocks[oldest].sequence)
          oldest = k;

      dropped[n_dropped++] = remove_block(oldest);
    }

    blocks[block_count++] = {ptr, size, now, ++sequence};
    kept_bytes += size;
    kept = true;

    start_timer = !timer_started;
    timer_started = true;
  }

  ReleaseSRWLockExclusive(&lock);

  for (int k = 0; k < n_dropped; k++)
    std::free(dropped[k]);

  if (start_timer)
  {
    // (if this fails the old blocks still leave when another one is freed)
    HANDLE timer = nullptr;
    CreateTimerQueueTimer(&timer,
                          nullptr,
                          trim_blocks,
                          nullptr,
                          trim_period_ms,
                          trim_period_ms,
                          WT_EXECUTEDEFAULT);
  }

  return kept;
}

// Gives every block which is kept back to the heap. Returns false if there was
// none.
bool release_blocks()
{
  void *dropped[max_blocks];
  int   n_dropped = 0;

  AcquireSRWLockExclusive(&lock);

  while (block_count > 0)
    dropped[n_dropped++] = remove_block(block_count - 1);

  ReleaseSRWLockExclusive(&lock);

  for (int k = 0; k < n_dropped; k++)
    std::free(dropped[k]);

  return n_dropped > 0;
}

void *allocate(size_t size)
{
  if (size == 0)
    size = 1;

  for (;;)
  {
    if (void *ptr = std::malloc(size))
      return ptr;

    // the memory which is kept may be what is missing
    if (release_blocks())
      continue;

    const std::new_handler handler = std::get_new_handler();

    if (!handler)
      throw std::bad_alloc();

    handler();
  }
}

} // namespace

void *operator new(size_t size)
{
  if (size >= min_block_size)
    if (void *ptr = take_block(size))
      return ptr;

  return allocate(size);
}

void *operator new[](size_t size) { return allocate(size); }

void operator delete(void *ptr) noexcept { std::free(ptr); }

void operator delete(void *ptr, size_t size) noexcept
{
  // (the size of the block is checked: keeping a block for a size it does not
  // have would give memory which does not exist to the next allocation)
  if (ptr && size >= min_block_size && _msize(ptr) >= size && keep_block(ptr, size))
    return;

  std::free(ptr);
}

void operator delete[](void *ptr) noexcept { std::free(ptr); }

void operator delete[](void *ptr, size_t) noexcept { std::free(ptr); }

#endif // _WIN32
