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

bool is_prime(unsigned long long int number)
{
    if (number <= 1)
        return 0;

    if (number == 2)
        return 1;


    if (number % 2 == 0)
        return 0;

    unsigned long long int sq = (unsigned long long int)std::sqrt(number);
    for (unsigned long long int i = 3; i <= sq; i += 2)
        if (number % i == 0)
            return 0;

    return 1;
}

struct Gate
{
    public:
        pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
        bool everything_started = 0;
        pthread_cond_t read_turn = PTHREAD_COND_INITIALIZER;

	int next_reader  = 0;
};

class Args
{
    public:
        int n = 0;

        int g_threads_count = 0;
        int o_thread_number = 0;

        double o_cpu_time = 0.;

        pthread_barrier_t* g_barrier = 0;
        STATUS* g_status = 0; // общая ошибка

	unsigned long long int o_start = 0;
        unsigned long long int o_end = 0;

        Gate* g_gate = 0; // нужно для входа в сами потоки, чтобы не было проблем с выходом и отчищением памяти
        STATUS o_status = STATUS::Ok;
    
    
	ulli* g_first_primes = 0;
	ulli* g_last_primes  = 0;

	ulli*           g_local_amount = 0;

	ulli*  g_deltas = 0;

	int g_total_amount = 0;

	//ulli g_total_block_count = 0;
	ulli o_current_block = 0;

	ulli max_delta = 0;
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
    int thread_number = args->o_thread_number;
    timespec begin, finish;
    int clock_status = clock_gettime(CLOCK_THREAD_CPUTIME_ID, &begin);

    pthread_mutex_lock(&gate->mutex);
    if (!gate->everything_started)
    {
        pthread_mutex_unlock(&gate->mutex);
        return 0;
    }

    // по одиночку заходим и присваиваем начальную зону
    while (gate->next_reader != thread_number)
        pthread_cond_wait(&gate->read_turn, &gate->mutex);

    args->o_status = *args->g_status;
    gate->next_reader++;
    pthread_cond_broadcast(&gate->read_turn);
    pthread_mutex_unlock(&gate->mutex);


    while (1)
    {
	ulli current_prime = 0;
	ulli prev_prime = 0;
	args->g_local_amount[thread_number] = 0;

	args->g_first_primes[thread_number] = 0;
	args->g_last_primes[thread_number] = 0;
	args->g_deltas[thread_number] = 0;
	
	for (ulli i = args->o_start; i < args->o_start + N; i++)
    	{
            if (is_prime(i))
	    {
                //std::fprintf(stderr, "founded prime: %llu\n", i);
		args->g_local_amount[thread_number]++;
		if (current_prime == 0)
		{
                    args->g_first_primes[thread_number] = i; 
		}
                else
                {
                    prev_prime = current_prime;
		    current_prime = i;
		}
                current_prime = i;
		
		if ((prev_prime != 0 && current_prime != 0) && (current_prime - prev_prime > args->g_deltas[thread_number]))
                {
                    args->g_deltas[thread_number] = current_prime - prev_prime;
		}

		args->g_last_primes[thread_number] = current_prime;
	    }

	    if (args->g_local_amount[thread_number] >= (ulli)args->n)
		    break;
	}
	
	pthread_barrier_wait(args->g_barrier);

	if (thread_number == 0)
	{
            for (int i = 0; i < args->g_threads_count; i++)
	    	args->g_total_amount += args->g_local_amount[i];
	    for (int i = 0; i < args->g_threads_count; i++)
	        (args + i)->g_total_amount = args->g_total_amount;
	}

	// pthread_barrier_wait(args->g_barrier);
	// подводим итоги
	// нулевой поток должен выбирать максимальную дельту по потокам и дельту на стыках
	if (thread_number == 0)
        {
            ulli max = 0;
	    for (int i = 0; i < args->g_threads_count; i++)
	        max = args->g_deltas[i] > max ? args->g_deltas[i] : max;
	    
            std::fprintf(stderr, "max_delta: %llu\n", max);
	}


	pthread_barrier_wait(args->g_barrier);

	if (args->g_total_amount >= args->n)
            break;

	args->o_start += (args->g_threads_count) * N;
	args->o_end  = args->o_start + N;


        //std::fprintf(stderr, "thread_num: %d, start: %llu, end: %llu\n", thread_number, args->o_start, args->o_end);
        //std::fprintf(stderr, "g_total_amout: %d\n", args->g_total_amount);
        
	//args->o_current_block += (args->g_threads_count - 1);
	//args->o_start = args->o_current_block * N;
	//args->o_end   = (args->o_current_block + 1) * N;
    }

    std::fprintf(stderr, "thread_num: %d, start: %llu, end: %llu\n", thread_number, args->o_start, args->o_end);
    std::fprintf(stderr, "g_total_amout: %d\n", args->g_total_amount);

    if (clock_status == 0 && clock_gettime(CLOCK_THREAD_CPUTIME_ID, &finish) == 0)
        args->o_cpu_time = (finish.tv_sec - begin.tv_sec) + (finish.tv_nsec - begin.tv_nsec) * 1e-9;
    else
        args->o_status = STATUS::ErrorClock;

    return 0;
}

int main(int argc, char** argv)
{
    int threads_count          = 0;
    int n = 0;
    pthread_t* threads         = 0;
    Args* args                 = 0;
    STATUS status              = STATUS::Ok;
    pthread_barrier_t barrier;
    Gate gate;
    ulli res = 0;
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

    if (threads_count <= 0 || n <= 2)
    {
        std::fprintf(stderr, "Error: p must be > 0 and n > 2\n");
        return STATUS::ErrorArguments;
    }

    // аллоцируем память
    try
    {
        threads = new pthread_t[threads_count];
        args    = new Args[threads_count];
    
        deltas = new unsigned long long int[threads_count];
	min_primes = new unsigned long long int[threads_count];
	max_primes = new unsigned long long int[threads_count];
        local_amount = new ulli[threads_count];
    }
    catch (const std::bad_alloc&)
    {
        if (threads)
            delete[] threads;
        if (args)
            delete[] args;
	if (deltas)
	    delete[] deltas;
	if (min_primes)
	    delete[] min_primes;
	if (max_primes)
	    delete[] max_primes;
	if (local_amount)
            delete[] local_amount;
        std::fprintf(stderr, "Error: cannot allocate memory for threads or args\n");
        return STATUS::ErrorResources;
    }

    // инициализируем барьер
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

    // инициализируем аргументы
    for (int i = 0; i < threads_count; i++)
    {
        args[i].n = n;

        args[i].g_threads_count = threads_count;
        args[i].o_thread_number = i;
        args[i].g_barrier       = &barrier;
        args[i].g_status        = &status;
        args[i].g_gate          = &gate;

        args[i].g_deltas = deltas;
	args[i].g_first_primes = min_primes;
	args[i].g_last_primes = max_primes;
        args[i].g_local_amount = local_amount;
	args[i].o_start = i * N;
	args[i].o_end   = args[i].o_start + N;

	//args[i].g_total_block_count = n / N + (n % N != 0);
	args[i].o_current_block = i;
    }

    pthread_mutex_lock(&gate.mutex);
    // запускаем потоки
    bool is_okay = 1; // при = 0 будет неправильно работать в случае одного потока, так как нечего запускать и все и так хорошо
    int thread_num;
    for (thread_num = 1; thread_num < threads_count; thread_num++)
    {
        is_okay = (pthread_create(threads + thread_num, 0, thread_function, args + thread_num) == 0);
        if (!is_okay)
            break;
    }
    gate.everything_started = is_okay;
    pthread_mutex_unlock(&gate.mutex);

    if (is_okay) // успешно запустились все потоки
    {
        thread_function(args + 0);
    }
    else
    {
        std::fprintf(stderr, "Error: couldn't start all threads\n");

        for (int t = 1; t < thread_num; t++)
            pthread_join(*(threads + t), 0);

        pthread_barrier_destroy(&barrier);
        pthread_cond_destroy(&gate.read_turn);
        pthread_mutex_destroy(&gate.mutex);

        delete[] args;
        delete[] threads;
	delete[] deltas;
	delete[] min_primes;
	delete[] max_primes;
	delete[] local_amount;

        return STATUS::ErrorResources;
    }

    // ждем окончания работы всех потоков
    for (int i = 1; i < threads_count; i++)
        pthread_join(*(threads + i), 0);

    if (status == STATUS::Ok)
    {
        for (int i = 0; i < threads_count; i++)
            if (args[i].o_status != STATUS::Ok)
            {
                status = args[i].o_status;
                break;
            }
    }

    if (status == STATUS::Ok)
    {
        std::fprintf(stdout, "RESULT %llu\n", res);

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

    // с уважением выходим из программы
    pthread_barrier_destroy(&barrier);
    pthread_cond_destroy(&gate.read_turn);
    pthread_mutex_destroy(&gate.mutex);

    delete[] args;
    delete[] threads;
    delete[] deltas;
    delete[] min_primes;
    delete[] max_primes;
    delete[] local_amount;
   
    return status;
}


