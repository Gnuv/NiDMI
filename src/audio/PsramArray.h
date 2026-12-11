#pragma once
/* AN ARRAY IN PSRAM, AS A PLAIN ARRAY (MESURES §431). The per-cue tables of the effects, the
 * instruments and the externals grew fourfold: in .bss they would have taken ~35 KB of internal RAM,
 * whose largest free block decides everything (RESSOURCES_CARTE.md). Allocated at static
 * initialisation — ESP-IDF has brought the PSRAM up before the constructors run — and seen as a
 * reference to an array: `for (Slot& s : slots)` and `&s - slots` keep working.
 *   Slot (&slots)[SLOTS] = psramArray<Slot, SLOTS>();
 * Internal RAM only if the PSRAM is short (never seen). Never freed. */
#include <esp_heap_caps.h>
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
