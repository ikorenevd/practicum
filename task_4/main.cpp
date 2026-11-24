#include "./headers_and_defines.h"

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
    public:
        pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
        bool everything_started = 0;
        pthread_cond_t read_turn = PTHREAD_COND_INITIALIZER;
        int next_reader = 0;
        FILE* file = 0;
        int read_count = 0;
        double left = 0.; // исходный сосед слева для следующего участка
};

class Args
{
    public:
        int g_threads_count = 0;
        int o_thread_number = 0;

        char* g_file_name = 0;

        double* g_array        = 0;
        int     g_array_length = 0;

        int o_start = 0;
        int o_end   = 0;

        double g_neighbours[3]; // 0 - элемент слева, 1,2 - два элемента справа

        int o_changed = 0;
        int o_result  = 0; // общий ответ
        double o_cpu_time = 0.;

        pthread_barrier_t* g_barrier = 0;
        STATUS* g_status = 0; // общая ошибка

        Gate* g_gate = 0; // нужно для входа в сами потоки, чтобы не было проблем с выходом и отчищением памяти
        STATUS o_status = STATUS::Ok;
    public:
        Args()                       = default;
        ~Args()                      = default;
        Args(const Args&)            = delete;
        Args(Args&&)                 = delete;
        Args& operator=(const Args&) = delete;
        Args& operator=(Args&&)      = delete;
};

STATUS read_array_part(Args* args)
{
    Gate* gate = args->g_gate;
    double* array = args->g_array;
    int start = args->o_start;
    int end   = args->o_end;

    if (args->o_thread_number == 0)
    {
        gate->file = std::fopen(args->g_file_name, "r");
        if (gate->file == 0)
            return STATUS::ErrorOpenFile;
    }

    int read_end = std::min(end + 2, args->g_array_length);
    for (; gate->read_count < read_end; gate->read_count++)
    {
        double* value = array + gate->read_count;
        if (std::fscanf(gate->file, "%lf", value) != 1 || !std::isfinite(*value))
            return STATUS::ErrorReadData;
    }

    if (start < end)
    {
        args->g_neighbours[0] = (start == 1 ? array[0] : gate->left);
        args->g_neighbours[1] = array[end];
        args->g_neighbours[2] = array[end + 1];
        gate->left = array[end - 1];
    }

    if (args->o_thread_number == args->g_threads_count - 1)
    {
        char extra;
        if (std::fscanf(gate->file, " %c", &extra) != EOF || std::ferror(gate->file))
            return STATUS::ErrorReadData;
    }
    return STATUS::Ok;
}

int change_array(Args* args)
{
    double* array = args->g_array;
    int start = args->o_start;
    int end   = args->o_end;
    int threads_count = args->g_threads_count;
    pthread_barrier_t* barrier = args->g_barrier;

    std::fprintf(stderr, "%d\n", args->o_thread_number);

    args->o_changed = 0;
    if (args->o_status == STATUS::Ok && start < end)
    {
        double prev = args->g_neighbours[0];
        double curr = array[start];
        double next = args->g_neighbours[1];
        if (start + 1 < end)
            next = array[start + 1];

        for (int i = start; i < end; i++)
        {
            double after;
            if (i + 2 < end)
                after = array[i + 2];
            else if (i + 2 == end)
                after = args->g_neighbours[1];
            else
                after = args->g_neighbours[2];

            double value = (prev + curr + next + after) / 4.;
            if (!std::isfinite(value))
                value = prev / 4. + curr / 4. + next / 4. + after / 4.;
            if (value < curr || value > curr)
                args->o_changed++;

            array[i] = value;

            // сдвигаем
            prev = curr;
            curr = next;
            next = after;
        }
    }

    pthread_barrier_wait(barrier);

    if (*args->g_status != STATUS::Ok)
        return 0;

    // нулевой поток суммирует количество изменений
    if (args->o_thread_number == 0)
        for (int i = 1; i < threads_count; i++)
            args[0].o_changed += args[i].o_changed;

    pthread_barrier_wait(barrier);
    return (args - args->o_thread_number)->o_changed;
}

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

    // по одиночку заходим и считаем часть файла
    while (gate->next_reader != thread_number)
        pthread_cond_wait(&gate->read_turn, &gate->mutex);

    if (*args->g_status == STATUS::Ok)
        *args->g_status = read_array_part(args);
    args->o_status = *args->g_status;

    gate->next_reader++;
    pthread_cond_broadcast(&gate->read_turn);
    pthread_mutex_unlock(&gate->mutex);

    args->o_result = change_array(args);
    if (clock_status == 0 && clock_gettime(CLOCK_THREAD_CPUTIME_ID, &finish) == 0)
        args->o_cpu_time = (finish.tv_sec - begin.tv_sec) + (finish.tv_nsec - begin.tv_nsec) * 1e-9;
    else
        args->o_status = STATUS::ErrorClock;

    return &args->o_result;
}

int main(int argc, char** argv)
{
    int threads_count          = 0;
    pthread_t* threads         = 0;
    Args* args                 = 0;
    STATUS status              = STATUS::Ok;
    pthread_barrier_t barrier;
    Gate gate;

    double* array = 0;
    int array_length;

    if (argc != 4)
    {
        std::fprintf(stderr, "Usage: %s p n filename\n", argv[0]);
        return STATUS::ErrorArguments;
    }

    if (!((std::sscanf(argv[1], "%d", &threads_count) == 1)
       && (std::sscanf(argv[2], "%d", &array_length) == 1)))
    {
        std::fprintf(stderr, "Error: couldn't read arguments\n");
        return STATUS::ErrorArguments;
    }

    if (threads_count <= 0 || array_length <= 0)
    {
        std::fprintf(stderr, "Error: p and n must be positive integers\n");
        return STATUS::ErrorArguments;
    }

    // аллоцируем память
    try
    {
        threads = new pthread_t[threads_count];
        args    = new Args[threads_count];
        array   = new double[array_length];
    }
    catch (const std::bad_alloc&)
    {
        if (threads)
            delete[] threads;
        if (args)
            delete[] args;
        if (array)
            delete[] array;
        std::fprintf(stderr, "Error: cannot allocate memory for threads or args\n");
        return STATUS::ErrorResources;
    }

    // инициализируем барьер
    if (pthread_barrier_init(&barrier, 0, threads_count) != 0)
    {
        delete[] threads;
        delete[] args;
        delete[] array;
        std::fprintf(stderr, "Error: couldn't init barrier\n");
        return STATUS::ErrorResources;
    }

    int count = (array_length > 3 ? array_length - 3 : 0);
    int base = count / threads_count;
    int remainder = count % threads_count;
    int start = 1;

    // инициализируем аргументы
    for (int i = 0; i < threads_count; i++)
    {
        args[i].g_threads_count = threads_count;
        args[i].o_thread_number = i;
        args[i].g_file_name     = argv[3];
        args[i].g_barrier       = &barrier;
        args[i].g_status        = &status;
        args[i].g_gate          = &gate;

        args[i].g_array         = array;
        args[i].g_array_length  = array_length;

        args[i].o_start = start;
        start += base + (i < remainder ? 1 : 0);
        args[i].o_end = start;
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
        delete[] array;

        return STATUS::ErrorResources;
    }

    // ждем окончания работы всех потоков
    for (int i = 1; i < threads_count; i++)
        pthread_join(*(threads + i), 0);

    if (gate.file != 0)
        std::fclose(gate.file);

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
        std::fprintf(stdout, "RESULT %d:", threads_count);
        for (int i = 0; i < array_length; i++)
            std::fprintf(stdout, " %10.3lf", array[i]);
        std::fprintf(stdout, "\nChanged: %d\n", args[0].o_result);

        double total_time = 0.;
        for (int i = 0; i < threads_count; i++)
        {
            std::fprintf(stdout, "Thread %d CPU time: %.9lf s\n", i, args[i].o_cpu_time);
            total_time += args[i].o_cpu_time;
        }
        std::fprintf(stdout, "Total CPU time:    %.9lf s\n", total_time);
    }
    else if (status == STATUS::ErrorOpenFile)
        std::fprintf(stderr, "Error: couldn't open file\n");
    else if (status == STATUS::ErrorReadData)
        std::fprintf(stderr, "Error: couldn't read array of %d finite numbers\n", array_length);
    else
        std::fprintf(stderr, "Error: couldn't measure thread CPU time\n");

    // с уважением выходим из программы
    pthread_barrier_destroy(&barrier);
    pthread_cond_destroy(&gate.read_turn);
    pthread_mutex_destroy(&gate.mutex);

    delete[] args;
    delete[] threads;
    delete[] array;

    return status;
}
