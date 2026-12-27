#include "gpu.h"
#include "gpu-kernels.h"
#include "pool.h"
#define CL_TARGET_OPENCL_VERSION 300
#include <CL/cl.h>
#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <mutex>


#define CLF(X) X(clGetPlatformIDs) X(clGetDeviceIDs) X(clGetDeviceInfo) X(clCreateContext) X(clCreateCommandQueueWithProperties) X(clCreateBuffer) X(clCreateImage) \
    X(clCreateProgramWithSource) X(clBuildProgram) X(clGetProgramBuildInfo) X(clCreateKernel) X(clSetKernelArg) X(clEnqueueNDRangeKernel) X(clFinish) X(clFlush) \
    X(clSVMAlloc) X(clSVMFree) X(clSetKernelArgSVMPointer) X(clSetKernelExecInfo) X(clReleaseMemObject) X(clReleaseKernel) X(clReleaseProgram) X(clReleaseCommandQueue) X(clReleaseContext)
#define D(f) static decltype(&f) p_##f;
CLF(D)
#undef D

namespace {

constexpr int PHASES = 97; // 48 проходов x (вход, выход) и словарь
constexpr double PATIENCE = 0.1; // сколько секунд видеоядро ждёт сигнала, прежде чем сдаться

struct Flags { alignas(256) std::atomic<uint32_t> go; alignas(256) std::atomic<uint32_t> done; alignas(256) std::atomic<uint32_t> dead; };

class Adreno : public Gpu {
public:
    bool open() {
        void * lib = nullptr;
        for (const char * n : { "libOpenCL.so", "/vendor/lib64/libOpenCL.so" }) { if (!lib) { lib = dlopen(n, RTLD_NOW); } }
        if (!lib) { return fail("нет libOpenCL"); }
#define L(f) p_##f = (decltype(&f)) dlsym(lib, #f); if (!p_##f) { return fail(#f); }
        CLF(L)
#undef L
        cl_platform_id pf;
        cl_uint n;
        if (p_clGetPlatformIDs(1, &pf, &n) || p_clGetDeviceIDs(pf, CL_DEVICE_TYPE_GPU, 1, &dev, &n)) { return fail("нет видеоядра"); }
        char s[256] = { 0 };
        p_clGetDeviceInfo(dev, CL_DEVICE_NAME, sizeof(s) - 1, s, nullptr);
        title = s;
        cl_device_svm_capabilities svm = 0;
        p_clGetDeviceInfo(dev, CL_DEVICE_SVM_CAPABILITIES, sizeof(svm), &svm, nullptr);
        if (!(svm & CL_DEVICE_SVM_FINE_GRAIN_BUFFER) || !(svm & CL_DEVICE_SVM_ATOMICS)) { return fail("нет общей памяти"); }
        std::vector<char> ext(65536);
        p_clGetDeviceInfo(dev, CL_DEVICE_EXTENSIONS, ext.size() - 1, ext.data(), nullptr);
        if (!strstr(ext.data(), "cl_khr_integer_dot_product")) { return fail("нет целочисленного произведения"); }
        std::vector<cl_context_properties> cp = { CL_CONTEXT_PLATFORM, (cl_context_properties) pf };
        if (strstr(ext.data(), "cl_qcom_perf_hint"))     { cp.insert(cp.end(), { 0x40C2, 0x40C3 }); } // держать высокую частоту
        if (strstr(ext.data(), "cl_qcom_priority_hint")) { cp.insert(cp.end(), { 0x40C9, 0x40CC }); } // уступать рисованию экрана
        cp.push_back(0);
        cl_int e;
        ctx = p_clCreateContext(cp.data(), 1, &dev, nullptr, nullptr, &e);
        if (e) { return fail("clCreateContext"); }
        q = p_clCreateCommandQueueWithProperties(ctx, dev, nullptr, &e);
        return !e || fail("clCreateCommandQueue");
    }

    ~Adreno() override {
        if (flags) { idle(); }
        {
            std::lock_guard<std::mutex> l(mutex);
            quit = true;
        }
        wake.notify_all();
        if (helper.joinable()) { helper.join(); }
        for (void * p : memory) { p_clSVMFree(ctx, p); }
        for (cl_mem m : objects) { p_clReleaseMemObject(m); }
        if (k_rows) { p_clReleaseKernel(k_rows); }
        if (k_sync) { p_clReleaseKernel(k_sync); }
        if (q)      { p_clReleaseCommandQueue(q); }
        if (ctx)    { p_clReleaseContext(ctx); }
    }

    std::string name() const override { return title; }

    void * alloc(size_t bytes) override {
        void * p = p_clSVMAlloc(ctx, CL_MEM_READ_WRITE | CL_MEM_SVM_FINE_GRAIN_BUFFER, bytes, 0);
        if (p) { memory.push_back(p); }
        return p;
    }

    bool setup(const int8_t * book, const int8_t * tail_book, Shared * shared) override {
        sh = shared;
        flags = (Flags *) p_clSVMAlloc(ctx, CL_MEM_READ_WRITE | CL_MEM_SVM_FINE_GRAIN_BUFFER | CL_MEM_SVM_ATOMICS, sizeof(Flags), 0);
        if (!flags) { return fail("память сигналов"); }
        std::vector<void *> ptrs = memory; // веса лежат здесь: видеоядро узнаёт их адреса из таблицы экспертов
        memory.push_back(flags);
        flags->go = 0; flags->done = 0; flags->dead = 0;
        cl_int e;
        const char * source = GPU_SOURCE;
        const size_t len = strlen(source);
        cl_program p = p_clCreateProgramWithSource(ctx, 1, &source, &len, &e);
        if (e || p_clBuildProgram(p, 1, &dev, "-cl-std=CL3.0", nullptr, nullptr)) {
            std::vector<char> log(8192);
            p_clGetProgramBuildInfo(p, dev, CL_PROGRAM_BUILD_LOG, log.size() - 1, log.data(), nullptr);
            return fail(log.data());
        }
        k_rows = p_clCreateKernel(p, "rows", &e);
        k_sync = p_clCreateKernel(p, "sync", &e);
        p_clReleaseProgram(p);
        if (!k_rows || !k_sync) { return fail("clCreateKernel"); }
        for (int i = 0; i < 2; ++i) { // таблица лежит дважды: в памяти констант и как картинка 32x32
            void * t = (void *) (i ? tail_book : book);
            consts[i] = p_clCreateBuffer(ctx, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, 4096, t, &e);
            if (e) { return fail("clCreateBuffer"); }
            objects.push_back(consts[i]);
            const cl_image_format f = { CL_R, CL_UNSIGNED_INT32 };
            cl_image_desc d = {};
            d.image_type  = CL_MEM_OBJECT_IMAGE2D;
            d.image_width = d.image_height = 32;
            images[i] = p_clCreateImage(ctx, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, &f, &d, t, &e);
            if (e) { return fail("clCreateImage"); }
            objects.push_back(images[i]);
        }
        if (p_clSetKernelExecInfo(k_rows, CL_KERNEL_EXEC_INFO_SVM_PTRS, ptrs.size()*sizeof(void *), ptrs.data())) { return fail("clSetKernelExecInfo"); }
        if (!calibrate()) { return fail("не отвечает"); }
        helper = std::thread([this] { prepare_loop(); });
        return true;
    }

    // ---- работа со словом ----

    bool begin(bool more) override {
        if (broken) { return false; }
        if (flags->dead.load(std::memory_order_acquire)) { reset(); }
        std::unique_lock<std::mutex> l(mutex);
        if (ready.empty() && !wanted && !building) { wanted = 1; wake.notify_all(); }
        come.wait(l, [&] { return !ready.empty() || broken; });
        if (broken) { return false; }
        now = ready.front();
        ready.erase(ready.begin());
        if (more && ready.empty() && !building) { wanted = 1; wake.notify_all(); }
        step = 0;
        return true;
    }

    void go() override {
        ++step;
        flags->go.store(now + step, std::memory_order_release);
        began = now_s();
    }

    void skip() override {
        sh->et[0].rate = 0;
        go();
    }

    void rest() override {
        double & t = usual[step & 1];
        const double left = began + 0.8*t - now_s();
        if (left > 50e-6 && !done()) { nap(left); }
        if (done()) { t *= 0.95; } // проспали: в следующий раз проснёмся раньше
    }

    bool done() const override { return (int32_t) (flags->done.load(std::memory_order_acquire) - (now + step)) >= 0; }

    bool wait() override {
        const double t = now_s();
        for (bool first = true; ; first = false) {
            for (int i = 0; i < 64; ++i) {
                if (done()) {
                    if (!first && step < PHASES) { usual[step & 1] += (std::min(now_s() - began, 0.003) - usual[step & 1])*0.1; }
                    return true;
                }
                cpu_relax();
            }
            if (flags->dead.load(std::memory_order_acquire)) { return false; }
            if (now_s() - t > 1.0) { broken = true; flags->dead = 1; return false; } // видеоядро зависло: дальше без него
        }
    }

    void idle() override {
        std::unique_lock<std::mutex> l(mutex);
        wanted = 0;
        come.wait(l, [&] { return !building; });
        l.unlock();
        if (!ready.empty()) { reset(); }
    }

private:
    int limit = 100000; // сколько раз проверять сигнал; число подбирается под скорость видеоядра
    cl_device_id     dev = nullptr;
    cl_context       ctx = nullptr;
    cl_command_queue q = nullptr;
    cl_kernel        k_rows = nullptr, k_sync = nullptr;
    cl_mem           consts[2] = {}, images[2] = {};
    std::vector<cl_mem> objects;
    std::vector<void *> memory;
    std::string      title;
    Flags  * flags = nullptr;
    Shared * sh    = nullptr;
    uint32_t now  = 0;              // номер первого сигнала текущего слова
    uint32_t step = 0, base = 0;
    double   began = 0, usual[2] = { 0, 0 }; // когда видеоядру дали последнюю часть и сколько обычно длятся выход и вход экспертов
    std::atomic<bool> broken { false };

    std::thread             helper;
    std::mutex              mutex;
    std::condition_variable wake, come;
    std::vector<uint32_t>   ready; // подготовленные слова: их первые сигналы
    int                     wanted = 0;
    bool                    building = false, quit = false;

    static bool fail(const char * what) {
        fprintf(stderr, "видеоядро не используется: %s\n", what);
        return false;
    }

    // Засечь, сколько длится проверка сигнала: ждём сигнал, которого не будет
    bool calibrate() {
        const size_t one = 1;
        const cl_uint never = 1, zero = 0;
        for (int pass = 0; pass < 2; ++pass) {
            flags->dead = 0;
            bool ok = ptr(k_sync, 0, &flags->done) && arg(k_sync, 1, zero) && ptr(k_sync, 2, &flags->go) && arg(k_sync, 3, never) && ptr(k_sync, 4, &flags->dead) && arg(k_sync, 5, limit);
            const double t = now_s();
            ok = ok && !p_clEnqueueNDRangeKernel(q, k_sync, 1, nullptr, &one, nullptr, 0, nullptr, nullptr) && !p_clFinish(q) && flags->dead == 1;
            if (!ok) { return false; }
            if (pass) { limit = (int) std::clamp(limit*PATIENCE/(now_s() - t), 1e4, 1e8); }
        }
        flags->dead = 0;
        return true;
    }

    // Выбросить всё, что стоит в очереди
    void reset() {
        flags->dead.store(1, std::memory_order_release);
        std::unique_lock<std::mutex> l(mutex);
        wanted = 0;
        come.wait(l, [&] { return !building; });
        p_clFinish(q);
        ready.clear();
        flags->dead.store(0, std::memory_order_release);
        flags->go.store(base, std::memory_order_release);
    }

    void prepare_loop() {
#ifdef __linux__
        cpu_set_t set; // подготовка идёт на экономичных ядрах
        CPU_ZERO(&set); CPU_SET(0, &set); CPU_SET(1, &set);
        sched_setaffinity(0, sizeof(set), &set);
#endif
        std::unique_lock<std::mutex> l(mutex);
        while (true) {
            wake.wait(l, [&] { return quit || wanted; });
            if (quit) { return; }
            wanted = 0;
            building = true;
            const uint32_t first = base;
            base += PHASES;
            l.unlock();
            const bool ok = enqueue(first);
            l.lock();
            building = false;
            if (ok) { ready.push_back(first); } else { broken = true; }
            come.notify_all();
        }
    }

    template <typename T> static bool arg(cl_kernel k, int i, const T & v) { return !p_clSetKernelArg(k, i, sizeof(T), &v); }
    static bool ptr(cl_kernel k, int i, const void * p) { return !p_clSetKernelArgSVMPointer(k, i, p); }

    bool enqueue(uint32_t first) {
        bool ok = true;
        const size_t one = 1, local[2] = { 128, 1 };
        ok &= ptr(k_sync, 0, &flags->done) && ptr(k_sync, 2, &flags->go) && ptr(k_sync, 4, &flags->dead) && arg(k_sync, 5, limit);
        ok &= ptr(k_rows, 8, &flags->dead) && !p_clSetKernelArg(k_rows, 9, 512, nullptr);
        for (int i = 0; i <= PHASES && ok; ++i) {
            const cl_uint done = first + i, next = i < PHASES ? first + i + 1 : 0; // последний ничего не ждёт
            ok &= arg(k_sync, 1, done) && arg(k_sync, 3, next) && !p_clEnqueueNDRangeKernel(q, k_sync, 1, nullptr, &one, nullptr, 0, nullptr, nullptr);
            if (i == PHASES) { break; }
            const Phase p  = i == PHASES - 1 ? WORDS : i & 1 ? LEAVE : ENTER;
            const int   nt = p == LEAVE ? 2 : 4, xs = p == LEAVE ? 288 : 0, t = p == WORDS;
            ok &= arg(k_rows, 0, consts[t]) && arg(k_rows, 1, images[t]) && arg(k_rows, 6, xs) && arg(k_rows, 7, nt);
            ok &= ptr(k_rows, 2, p == ENTER ? sh->xg : p == LEAVE ? sh->xd[0] : sh->xt) && ptr(k_rows, 3, p == ENTER ? sh->eg : p == LEAVE ? sh->ed : sh->et);
            ok &= ptr(k_rows, 4, p == ENTER ? sh->vg : p == LEAVE ? sh->vd[0] : sh->vt) && ptr(k_rows, 5, p == ENTER ? sh->gu[0] : p == LEAVE ? sh->dn[0] : sh->tail);
            const size_t global[2] = { (size_t) (p == WORDS ? Shared::TAIL : 2304)*nt, p == WORDS ? 1u : 8u };
            ok &= !p_clEnqueueNDRangeKernel(q, k_rows, 2, nullptr, global, local, 0, nullptr, nullptr);
        }
        return ok && !p_clFlush(q);
    }
};

}

std::unique_ptr<Gpu> Gpu::create() {
    auto g = std::make_unique<Adreno>();
    if (!g->open()) { return nullptr; }
    return g;
}
