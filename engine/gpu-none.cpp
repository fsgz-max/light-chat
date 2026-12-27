// Сборка без видеоядра (для проверки на компьютере)
#include "gpu.h"
std::unique_ptr<Gpu> Gpu::create() { return nullptr; }
