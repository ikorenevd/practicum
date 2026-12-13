#include "./headers_and_defines.h"

#define N 2000

using ulli = unsigned long long int;

enum STATUS
{
    Ok             = 0,
    ErrorOpenFile  = 1,
    ErrorReadData  = 2,
    ErrorArguments = 3,
    ErrorResources = 4,
    ErrorClock     = 5
};

bool is_prime(ulli number)
{
    if (number <= 1)
        return 0;

    if (number == 2)
        return 1;

    if (number % 2 == 0)
        return 0;

    ulli sq = (ulli)std::sqrt(number);
    for (ulli i = 3; i <= sq; i += 2)
        if (number % i == 0)
            return 0;

    return 1;
}

struct Gate
{
    pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
    bool everything_started = 0;
};

struct Result
{
    ulli total_amount = 0;
    ulli max_delta = 0;
};

class Args
{
    public:
        int n = 0;
        int g_threads_count = 0;
        int o_thread_number = 0;

        double o_cpu_time = 0.;
        ulli o_result = 0;
        STATUS o_status = STATUS::Ok;

        pthread_barrier_t* g_barrier = 0;
        Gate* g_gate = 0;
        Result* g_result = 0;

        ulli* g_first_primes = 0;
        ulli* g_last_primes = 0;
        ulli* g_local_amount = 0;
        ulli* g_deltas = 0;

    public:
        Args()                       = default;
        ~Args()                      = default;
        Args(const Args&)            = delete;
        Args(Args&&)                 = delete;
        Args& operator=(const Args&) = delete;
        Args& operator=(Args&&)      = delete;
};

void* thread_function(void* _args)
{
    Args* args = (Args*)_args;
    Gate* gate = args->g_gate;
    timespec begin, finish;
    int clock_status = clock_gettime(CLOCK_THREAD_CPUTIME_ID, &begin);

    pthread_mutex_lock(&gate->mutex);
    if (!gate->everything_started)
    {
        pthread_mutex_unlock(&gate->mutex);
        return 0;
    }

    pthread_mutex_unlock(&gate->mutex);

    int m = args->o_thread_number;
    int p = args->g_threads_count;
    ulli n = args->n;
    ulli last_prime = 0;
    ulli& total = args->g_result->total_amount;
    ulli& max_delta = args->g_result->max_delta;

    for (ulli start = (ulli)m * N; ; start += (ulli)p * N)
    {
        ulli count = 0;
        ulli first = 0;
        ulli last = 0;
        ulli delta = 0;

        for (ulli i = start; i < start + N && count < n - total; i++)
        {
            if (!is_prime(i))
                continue;

            if (count == 0)
                first = i;
            else
                delta = std::max(delta, i - last);

            last = i;
            count++;
        }

        args->g_local_amount[m] = count;
        args->g_first_primes[m] = first;
        args->g_last_primes[m] = last;
        args->g_deltas[m] = delta;

        pthread_barrier_wait(args->g_barrier);

        if (m == 0)
        {
            for (int i = 0; i < p && total < n; i++)
            {
                count = args->g_local_amount[i];
                if (count == 0)
                    continue;

                if (count > n - total)
                {
                    ulli block_start = start + (ulli)i * N;
                    for (ulli j = block_start; j < block_start + N && total < n; j++)
                    {
                        if (!is_prime(j))
                            continue;

                        if (last_prime != 0)
                            max_delta = std::max(max_delta, j - last_prime);

                        last_prime = j;
                        total++;
                    }
                    break;
                }

                if (last_prime != 0)
                    max_delta = std::max(max_delta, args->g_first_primes[i] - last_prime);

                max_delta = std::max(max_delta, args->g_deltas[i]);
                last_prime = args->g_last_primes[i];
                total += count;
            }
        }

        pthread_barrier_wait(args->g_barrier);

        if (total == n)
            break;
    }

    args->o_result = max_delta;

    if (clock_status == 0 && clock_gettime(CLOCK_THREAD_CPUTIME_ID, &finish) == 0)
        args->o_cpu_time = (finish.tv_sec - begin.tv_sec) + (finish.tv_nsec - begin.tv_nsec) * 1e-9;
    else
        args->o_status = STATUS::ErrorClock;

    return 0;
}

int main(int argc, char** argv)
{
    int threads_count          = 0;
    int n                      = 0;
    pthread_t* threads         = 0;
    Args* args                 = 0;
    STATUS status              = STATUS::Ok;
    pthread_barrier_t barrier;
    Gate gate;
    Result result;
    ulli* deltas = 0;
    ulli* min_primes = 0;
    ulli* max_primes = 0;
    ulli* local_amount = 0;

    if (argc != 3)
    {
        std::fprintf(stderr, "Usage: %s p n\n", argv[0]);
        return STATUS::ErrorArguments;
    }

    if (!((std::sscanf(argv[1], "%d", &threads_count) == 1)
       && (std::sscanf(argv[2], "%d", &n) == 1)))
    {
        std::fprintf(stderr, "Error: couldn't read arguments\n");
        return STATUS::ErrorArguments;
    }

    if (threads_count <= 0 || n < 2)
    {
        std::fprintf(stderr, "Error: p must be > 0 and n >= 2\n");
        return STATUS::ErrorArguments;
    }

    try
    {
        threads = new pthread_t[threads_count];
        args    = new Args[threads_count];

        deltas = new ulli[threads_count];
        min_primes = new ulli[threads_count];
        max_primes = new ulli[threads_count];
        local_amount = new ulli[threads_count];
    }
    catch (const std::bad_alloc&)
    {
        delete[] threads;
        delete[] args;
        delete[] deltas;
        delete[] min_primes;
        delete[] max_primes;
        delete[] local_amount;
        std::fprintf(stderr, "Error: cannot allocate memory for threads or args\n");
        return STATUS::ErrorResources;
    }

    if (pthread_barrier_init(&barrier, 0, threads_count) != 0)
    {
        delete[] threads;
        delete[] args;
        delete[] deltas;
        delete[] min_primes;
        delete[] max_primes;
        delete[] local_amount;
        std::fprintf(stderr, "Error: couldn't init barrier\n");
        return STATUS::ErrorResources;
    }

    for (int i = 0; i < threads_count; i++)
    {
        args[i].n = n;

        args[i].g_threads_count = threads_count;
        args[i].o_thread_number = i;
        args[i].g_barrier       = &barrier;
        args[i].g_result        = &result;
        args[i].g_gate          = &gate;

        args[i].g_deltas       = deltas;
        args[i].g_first_primes = min_primes;
        args[i].g_last_primes  = max_primes;
        args[i].g_local_amount = local_amount;
    }

    pthread_mutex_lock(&gate.mutex);
    bool is_okay = 1;
    int thread_num;
    for (thread_num = 1; thread_num < threads_count; thread_num++)
    {
        is_okay = (pthread_create(threads + thread_num, 0, thread_function, args + thread_num) == 0);
        if (!is_okay)
            break;
    }
    gate.everything_started = is_okay;
    pthread_mutex_unlock(&gate.mutex);

    if (is_okay)
    {
        thread_function(args + 0);
    }
    else
    {
        std::fprintf(stderr, "Error: couldn't start all threads\n");

        for (int t = 1; t < thread_num; t++)
            pthread_join(*(threads + t), 0);

        pthread_barrier_destroy(&barrier);
        pthread_mutex_destroy(&gate.mutex);

        delete[] args;
        delete[] threads;
        delete[] deltas;
        delete[] min_primes;
        delete[] max_primes;
        delete[] local_amount;

        return STATUS::ErrorResources;
    }

    for (int i = 1; i < threads_count; i++)
        pthread_join(*(threads + i), 0);

    for (int i = 0; i < threads_count; i++)
        if (args[i].o_status != STATUS::Ok)
        {
            status = args[i].o_status;
            break;
        }

    if (status == STATUS::Ok)
    {
        ulli res = args[0].o_result;
        std::printf("Result = %llu\n", res);

        double total_time = 0.;
        for (int i = 0; i < threads_count; i++)
        {
            std::fprintf(stdout, "Thread %d CPU time: %.9lf s\n", i, args[i].o_cpu_time);
            total_time += args[i].o_cpu_time;
        }
        std::fprintf(stdout, "Total CPU time:    %.9lf s\n", total_time);
    }
    else
        std::fprintf(stderr, "Error: couldn't measure thread CPU time\n");

    pthread_barrier_destroy(&barrier);
    pthread_mutex_destroy(&gate.mutex);

    delete[] args;
    delete[] threads;
    delete[] deltas;
    delete[] min_primes;
    delete[] max_primes;
    delete[] local_amount;

    return status;
}


