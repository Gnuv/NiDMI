#pragma once
/* AN ARRAY IN PSRAM, AS A PLAIN ARRAY (MESURES §431). The per-cue tables of the effects, the
 * instruments and the externals grew fourfold: in .bss they would have taken ~35 KB of internal RAM,
 * whose largest free block decides everything (RESSOURCES_CARTE.md). Allocated at static
 * initialisation — ESP-IDF has brought the PSRAM up before the constructors run — and seen as a
 * reference to an array: `for (Slot& s : slots)` and `&s - slots` keep working.
 *   Slot (&slots)[SLOTS] = psramArray<Slot, SLOTS>();
 * Internal RAM only if the PSRAM is short (never seen). Never freed. */
#include <esp_heap_caps.h>
#include <sdkconfig.h>
#include <atomic>
#include <new>
#include <stdlib.h>

template <class T, size_t N>
T (&psramArray())[N] {
  void* p = heap_caps_calloc(N, sizeof(T), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!p) p = calloc(N, sizeof(T));
  T* a = static_cast<T*>(p);
  for (size_t i = 0; i < N; i++) new (&a[i]) T();
  return *reinterpret_cast<T(*)[N]>(a);
}

/* SMALL ALLOCATIONS TO PSRAM, FOR A MOMENT (MESURES §349, §478). Arduino's malloc keeps every block under
 * CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL (4 KB) in INTERNAL RAM: the Strings and the shared_ptr control blocks of
 * a long-lived table end up there, a few dozen bytes each — 139 externals of the SD's reserve held ~20 KB of it.
 * While one of these lives, malloc goes to PSRAM first; what needs internal RAM (DMA, FreeRTOS objects) asks for
 * it by its caps. Global: keep it short — a copy into a table, a registration —, never around a wait. Nested
 * ones, from any task, restore the threshold only when the last one ends. */
inline std::atomic<int>& psramSmallDepth() { static std::atomic<int> d{0}; return d; }
struct PsramSmallAllocs {
  PsramSmallAllocs()  { if (psramSmallDepth()++ == 0) heap_caps_malloc_extmem_enable(1); }
  ~PsramSmallAllocs() { if (--psramSmallDepth() == 0) heap_caps_malloc_extmem_enable(CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL); }
  PsramSmallAllocs(const PsramSmallAllocs&) = delete;
  PsramSmallAllocs& operator=(const PsramSmallAllocs&) = delete;
};

/* An allocator in PSRAM (internal RAM if it is short): for a shared_ptr's control block, its third argument. */
template <class T>
struct PsramAllocator {
  using value_type = T;
  PsramAllocator() = default;
  template <class U> PsramAllocator(const PsramAllocator<U>&) {}
  T* allocate(size_t n) {
    void* p = heap_caps_malloc(n * sizeof(T), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) p = malloc(n * sizeof(T));
    return static_cast<T*>(p);
  }
  void deallocate(T* p, size_t) { heap_caps_free(p); }
  template <class U> bool operator==(const PsramAllocator<U>&) const { return true; }
  template <class U> bool operator!=(const PsramAllocator<U>&) const { return false; }
};
