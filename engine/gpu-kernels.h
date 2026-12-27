// Программы видеоядра (OpenCL C)
#pragma once

static const char * GPU_SOURCE = R"CLC(
#pragma OPENCL EXTENSION cl_khr_integer_dot_product : enable
#define U8(n) (ushort8) (n)

// Таблица: 1024 четвёрки весов. Номер: 10 бит записи, младшие 2 бита - поворот четвёрки
#define SPIN(i) (uint) (-(((i) & 3) << 3))
#define TX(i) rotate(read_imageui(T, (int2) (((i) >> 2) & 31, (i) >> 7)).x, SPIN(i))
#define TC(i) rotate(C[(int) ((i) >> 2)], SPIN(i))
#define DOT(k) dot_4x8packed_ss_int(v.s##k, x.s##k) + dot_4x8packed_ss_int(on.s##k, x.s##k)

// 8 состояний кода -> 32 веса, умноженные на 32 числа вектора. Все запросы к таблице выдаются сразу: ждать приходится один раз.
// Шаги 3 и 7 берут её из памяти констант, остальные из картинки: видеоядро читает двумя путями одновременно
inline int block(ushort8 m, uint8 x, __read_only image2d_t T, __constant uint * C) {
  m ^= m >> U8(8); m *= U8(0x88B5); m ^= m >> U8(7); m *= U8(0xDB2D); m ^= m >> U8(9);
  m = (m << U8(2)) | (m >> U8(14));
  const ushort8 i = m & U8(0xFFF);
  const uint8 w = (uint8) (TX(i.s0), TX(i.s1), TX(i.s2), TC(i.s3), TX(i.s4), TX(i.s5), TX(i.s6), TC(i.s7));
  const uint8 on = mul24(convert_uint8(m >> U8(12)), (uint8) 0x00204081u) & 0x01010101u, v = w ^ ((on << 8) - on); // знаки
  return DOT(0) + DOT(1) + DOT(2) + DOT(3) + DOT(4) + DOT(5) + DOT(6) + DOT(7);
}

// 16 бит потока на расстоянии q от конца блока; a0 - последнее слово, a1 и a2 - предыдущие
#define PART(hi, lo, q) ((q) > 16 ? ((hi) << ((32 - (q)) & 31)) | ((lo) >> (q)) : (lo) >> (q))
#define BITS(q) (ushort) ((q) < 32 ? PART(a1, a0, (q) & 31) : PART(a2, a1, (q) & 31))
#define STATES(R, L) (ushort8) (BITS(7*R + L), BITS(6*R + L), BITS(5*R + L), BITS(4*R + L), BITS(3*R + L), BITS(2*R + L), BITS(R + L), BITS(L))
#define ADD(m) acc += block(m, vload8(i, X), T, C)

// Плитка: 144 шага по 4 веса, на шаг приходит rate новых бит. p - слова одной строки, лежат через 32
int tile(__constant uint * C, __read_only image2d_t T, __global const uint * p, __global const uint * X, int rate) {
  int acc = 0, i = 0;
  if (rate == 4) {
    uint a1 = p[32*17], a2 = 0; // первые шаги заходят на конец плитки
    for (; i < 18; ++i) { const uint a0 = p[32*i]; ADD(STATES(4, 0)); a1 = a0; }
  } else if (rate == 8) {
    uint a2 = p[32*35];
    for (; i < 18; ++i) { const uint a1 = p[64*i], a0 = p[64*i + 32]; ADD(STATES(8, 0)); a2 = a0; }
  } else if (rate == 6) {
    uint last = p[32*26];
    for (; i < 18; ++i) {
      const uint u = p[48*i], v = p[48*i + 32], w = p[48*i + 64];
      { const uint a2 = last, a1 = u, a0 = v; ADD(STATES(6, 16)); }
      ++i;
      { const uint a2 = u, a1 = v, a0 = w; ADD(STATES(6, 0)); }
      last = w;
    }
  } else { // 5 и 7: конец блока попадает в середину слова
    uint w0 = p[0], w1 = 0;
    int had = 0;
    for (; i < 18; ++i) {
      const int e = 15 + 8*rate*(i + 1), k = e >> 5, left = 31 - (e & 31);
      const uint w2 = k - had == 2 ? w0 : w1;
      w1 = p[32*(k - 1)]; w0 = p[32*k]; had = k;
      const uint a0 = (w0 >> left) | ((w1 << 1) << (31 - left)), a1 = (w1 >> left) | ((w2 << 1) << (31 - left)), a2 = w2 >> left;
      ushort8 m;
      if (rate == 5) m = STATES(5, 0); else m = STATES(7, 0);
      ADD(m);
    }
  }
  return acc;
}

// Группа нитей: 32 строки x плитки, сумма по плиткам в местной памяти
__kernel __attribute__((reqd_work_group_size(128, 1, 1))) void rows(__constant uint * C __attribute__((max_constant_size(4096))), __read_only image2d_t T,
    __global const uint * X, __global const long * E, __global const float * V, __global float * D, int xs, int nt, __global const uint * dead, __local float * L) {
  const int e = get_global_id(1), rate = (int) E[2*e + 1];
  if (*dead || !rate) return; // rate 0 - эту часть пропустить
  const int g = get_global_id(0), nw = (144*rate + 31) >> 5, r = g & 31, j = (g >> 5) & (nt - 1), blk = (g >> 5)/nt, l = get_local_id(0);
  __global const uint * W = (__global const uint *) E[2*e];
  L[l] = (float) tile(C, T, W + (blk*nt + j)*32*nw + r, X + xs*e + 144*j, rate)*V[(xs ? e : 0)*nt + j];
  work_group_barrier(CLK_LOCAL_MEM_FENCE);
  if (nt == 4) { if (l < 32) D[e*2304 + blk*32 + r] = L[l] + L[l + 32] + L[l + 64] + L[l + 96]; }
  else if (j == 0) D[e*2304 + blk*32 + r] = L[l] + L[l + 32];
}

// Сообщить, что прошлая часть готова, и ждать следующую. Ожидание ограничено: иначе занятый процессор подвесил бы экран
__kernel void sync(__global atomic_uint * done, uint d, __global atomic_uint * go, uint seq, __global atomic_uint * dead, int limit) {
  if (atomic_load_explicit(dead, memory_order_acquire, memory_scope_all_svm_devices)) return;
  atomic_store_explicit(done, d, memory_order_release, memory_scope_all_svm_devices);
  for (int i = 0; i < limit; ++i) if (atomic_load_explicit(go, memory_order_acquire, memory_scope_all_svm_devices) >= seq) return;
  atomic_store_explicit(dead, 1u, memory_order_release, memory_scope_all_svm_devices);
}
)CLC";
