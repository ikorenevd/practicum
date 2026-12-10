#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <new>
#include <pthread.h>
#ifdef __APPLE__
#include "pthread_barrier_t.h"
#endif

enum STATUS
{
    Ok             = 0,
    ErrorOpenFile  = 1,
    ErrorReadData  = 2,
    ErrorArguments = 3,
    ErrorResources = 4,
    ErrorClock     = 5
};

struct Gate
{
    pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
    bool everything_started = false;
};

struct Args
{
    double* g_array = 0;
    double* g_values = 0;
    int g_n1 = 0;
    int g_n2 = 0;
    int g_threads_count = 0;
    int o_thread_number = 0;
    pthread_barrier_t* g_barrier = 0;
    Gate* g_gate = 0;

    size_t o_changed = 0;
    size_t o_result = 0;
    double o_cpu_time = 0.;
    STATUS o_status = Ok;
};

bool read_positive_int(const char* text, int& value)
{
    text += std::strspn(text, " \t\n\r\f\v");
    if (*text == '+')
        text++;
    while (*text == '0')
        text++;

    char extra;
    long number;
    if (*text < '1' || *text > '9' ||
        std::sscanf(text, "%10ld%c", &number, &extra) != 1 || number > INT_MAX)
        return false;
    value = (int)number;
    return true;
}

STATUS read_matrix(const char* filename, double* array, size_t count)
{
    FILE* file = std::fopen(filename, "r");
    if (file == 0)
        return ErrorOpenFile;

    STATUS status = Ok;
    for (size_t i = 0; i < count; i++)
        if (std::fscanf(file, "%lf", array + i) != 1 || std::isnan(array[i]))
        {
            status = ErrorReadData;
            break;
        }

    char extra;
    if (status == Ok && (std::fscanf(file, " %c", &extra) != EOF || std::ferror(file)))
        status = ErrorReadData;
    std::fclose(file);
    return status;
}

double geometric_mean(double up, double down, double left, double right, double current)
{
    auto bounds = std::minmax({std::fabs(up), std::fabs(down), std::fabs(left), std::fabs(right)});
    if (bounds.first <= 0.)
        return 0.;

    int negative_count = (up < 0.) + (down < 0.) + (left < 0.) + (right < 0.);
    if (negative_count % 2 != 0)
        return current;
    if (bounds.first >= bounds.second)
        return bounds.first;

    return std::sqrt(std::sqrt(up * down * left * right));
}

size_t change_array(double* a, int n1, int n2, int m, int p, Args* args)
{
    size_t width = std::max(n2 - 2, 0);
    size_t count = width * std::max(n1 - 2, 0);
    size_t base = count / p;
    int remainder = (int)(count % p);
    size_t start = m * base + std::min(m, remainder);
    size_t end = start + base + (m < remainder);
    double* values = args[m].g_values;
    size_t changed = 0;

    for (size_t k = start; k < end; k++)
    {
        size_t i = (k / width + 1) * n2 + (k % width + 1);
        values[k] = geometric_mean(a[i - n2], a[i + n2], a[i - 1], a[i + 1], a[i]);
        if (values[k] < a[i] || values[k] > a[i])
            changed++;
    }

    args[m].o_changed = changed;
    pthread_barrier_wait(args[m].g_barrier);

    for (size_t k = start; k < end; k++)
    {
        size_t i = (k / width + 1) * n2 + (k % width + 1);
        a[i] = values[k];
    }
    if (m == 0)
        for (int t = 1; t < p; t++)
            args[0].o_changed += args[t].o_changed;

    pthread_barrier_wait(args[m].g_barrier);
    return args[0].o_changed;
}

void* thread_function(void* data)
{
    Args* args = (Args*)data;
    Gate* gate = args->g_gate;
    pthread_mutex_lock(&gate->mutex);
    bool started = gate->everything_started;
    pthread_mutex_unlock(&gate->mutex);
    if (!started)
        return 0;

    timespec begin, finish;
    int clock_status = clock_gettime(CLOCK_THREAD_CPUTIME_ID, &begin);
    int m = args->o_thread_number;
    args->o_result = change_array(args->g_array, args->g_n1, args->g_n2, m,
                                  args->g_threads_count, args - m);
    if (clock_status == 0 && clock_gettime(CLOCK_THREAD_CPUTIME_ID, &finish) == 0)
        args->o_cpu_time = (finish.tv_sec - begin.tv_sec) + (finish.tv_nsec - begin.tv_nsec) * 1e-9;
    else
        args->o_status = ErrorClock;
    return &args->o_result;
}

STATUS run_threads(double* array, double* values, int n1, int n2, int p, Args* args, pthread_t* threads)
{
    pthread_barrier_t barrier;
    if (pthread_barrier_init(&barrier, 0, p) != 0)
        return ErrorResources;
    Gate gate;
    for (int i = 0; i < p; i++)
    {
        args[i].g_array = array;
        args[i].g_values = values;
        args[i].g_n1 = n1;
        args[i].g_n2 = n2;
        args[i].g_threads_count = p;
        args[i].o_thread_number = i;
        args[i].g_barrier = &barrier;
        args[i].g_gate = &gate;
    }

    pthread_mutex_lock(&gate.mutex);
    int t = 1;
    for (; t < p; t++)
        if (pthread_create(threads + t, 0, thread_function, args + t) != 0)
            break;
    gate.everything_started = (t == p);
    pthread_mutex_unlock(&gate.mutex);

    if (t == p)
        thread_function(args);
    for (int i = 1; i < t; i++)
        pthread_join(threads[i], 0);
    pthread_barrier_destroy(&barrier);
    pthread_mutex_destroy(&gate.mutex);

    if (t != p)
        return ErrorResources;
    for (int i = 0; i < p; i++)
        if (args[i].o_status != Ok)
            return args[i].o_status;
    return Ok;
}

void print_result(const double* array, int n1, int n2, int p, const Args* args)
{
    for (int i = 0; i < n1; i++)
    {
        const double* row = array + (size_t)i * n2;
        for (int j = 0; j < n2; j++)
            std::printf(j == 0 ? "%.17g" : " %.17g", row[j]);
        std::printf("\n");
    }
    std::printf("Changed: %zu\n", args[0].o_result);
    double total_time = 0.;
    for (int i = 0; i < p; i++)
    {
        std::printf("Thread %d CPU time: %.9f s\n", i, args[i].o_cpu_time);
        total_time += args[i].o_cpu_time;
    }
    std::printf("Total CPU time: %.9f s\n", total_time);
}

int main(int argc, char** argv)
{
    int p, n1, n2;
    if (argc != 5 || !read_positive_int(argv[1], p) ||
        !read_positive_int(argv[2], n1) || !read_positive_int(argv[3], n2))
    {
        std::fprintf(stderr, "Usage: %s p n1 n2 filename (positive integers required)\n", argv[0]);
        return ErrorArguments;
    }
    if ((size_t)n1 > SIZE_MAX / sizeof(double) / n2)
    {
        std::fprintf(stderr, "Error: matrix is too large\n");
        return ErrorResources;
    }

    size_t count = (size_t)n1 * n2;
    double* array = 0;
    double* values = 0;
    Args* args = 0;
    pthread_t* threads = 0;
    STATUS status;
    try
    {
        array = new double[count];
        status = read_matrix(argv[4], array, count);
        if (status == Ok)
        {
            values = new double[(size_t)std::max(n1 - 2, 0) * std::max(n2 - 2, 0)];
            args = new Args[p];
            threads = new pthread_t[p];
            status = run_threads(array, values, n1, n2, p, args, threads);
        }
    }
    catch (const std::bad_alloc&)
    {
        status = ErrorResources;
    }

    if (status == Ok)
        print_result(array, n1, n2, p, args);
    else if (status == ErrorOpenFile)
        std::fprintf(stderr, "Error: couldn't open file\n");
    else if (status == ErrorReadData)
        std::fprintf(stderr, "Error: expected %zu numbers in the file\n", count);
    else if (status == ErrorResources)
        std::fprintf(stderr, "Error: couldn't allocate memory or start threads\n");
    else
        std::fprintf(stderr, "Error: couldn't measure thread CPU time\n");

    delete[] threads;
    delete[] args;
    delete[] values;
    delete[] array;
    return status;
}
