#pragma once
// "dibujados" no existe en las versiones anteriores a b9e8a0d3.
template <typename T> static auto dibujados(const T &s, int) -> decltype((unsigned long)s.drawn) { return s.drawn; }
template <typename T> static unsigned long dibujados(const T &, long) { return 0; }
