#pragma once

#include <cstdint>
#include <type_traits>

namespace dxvk::gl {

  template<typename H, typename T>
  H toHandle(const T* object) {
    if constexpr (std::is_pointer_v<H>)
      return reinterpret_cast<H>(const_cast<T*>(object));
    else
      return H(reinterpret_cast<uintptr_t>(object));
  }


  template<typename T, typename H>
  T* fromHandle(H handle) {
    if constexpr (std::is_pointer_v<H>)
      return reinterpret_cast<T*>(handle);
    else
      return reinterpret_cast<T*>(uintptr_t(handle));
  }

}
