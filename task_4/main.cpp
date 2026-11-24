#include "./headers_and_defines.h"

enum STATUS
{
    EmptySeq      =  2,
    Finished      =  1,
    Ok            =  0,
    ErrorOpenFile = -1,
    ErrorReadData = -2
};

struct Gate
{
    public:
        pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
        bool everything_started = 0;
};

bool is_equal(double a, double b)
{
    if (!std::isfinite(a) || !std::isfinite(b))
        return 0;

    return ((std::abs(a - b) <= MACHINE_EPS * std::max(std::fabs(a), std::fabs(b))) ? 1 : 0);
}

class Args
{
    public:
        int g_threads_count = 0;
        int o_thread_number = 0;

        char* g_file_name = 0;

        double* g_array        = 0;
        int     g_array_length = 0;

        int o_start = 0;
        int o_end = 0;

        double g_neighbours[3]; // 0 - элемент слева, 1,2 - два элемента справа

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

void* thread_function(void* _args)
{
    Args* args = (Args*)_args;
    Gate* gate = args->g_gate;
    bool is_others_okay = 0;
    pthread_barrier_t* barrier = args->g_barrier;
    int thread_number = args->o_thread_number;
    int threads_count = args->g_threads_count;

    int length = args->g_array_length;
    double* array = args->g_array;
    
    int start = args->o_start;
    int end   = args->o_end;


    // ждем пока остальные потоки запустяться
    pthread_mutex_lock(&gate->mutex);
    is_others_okay = gate->everything_started;
    pthread_mutex_unlock(&gate->mutex);

    // проверяем это
    if (!is_others_okay)
        return 0;


    pthread_barrier_wait(barrier);

    // Поток 0 проверяет на ошибки все потоки
    if (thread_number == 0)
        for (int i = 0; i < threads_count; i++)
            if (args[i].o_status != STATUS::Ok)
            {
                *args->g_status = args[i].o_status;
                break;
            }

    // ждем пока первый поток проверить ошибки и сообщит всем остальным потокам
    pthread_barrier_wait(barrier);

    // если что-то пошло не так, то выходим
    if (*args->g_status != STATUS::Ok)
        return 0;

    pthread_barrier_wait(barrier);

    // нулевой поток будет заниматься считыванием файла
    if (thread_number == 0)
    {
        FILE* fi = std::fopen(args->g_file_name, "r");
        if (fi != 0)
        {
            for (int i = 0; i < length; i++)
            {
                double* value = array + i;
                if (std::fscanf(fi, "%lf", value) != 1 || std::isnan(*value) || std::isinf(*value))
                {
                    std::fclose(fi);
                    *args->g_status = STATUS::ErrorReadData;
                    break;
                }
            }

            char extra;
            bool valid = std::fscanf(fi, " %c", &extra) == EOF && !std::ferror(fi);
            std::fclose(fi);
            
            if (!valid)
                *args->g_status = STATUS::ErrorReadData;
        }
        else
            *args->g_status = STATUS::ErrorOpenFile;
    }

    pthread_barrier_wait(barrier);

    if (*args->g_status != STATUS::Ok)
        return 0;

    pthread_barrier_wait(barrier);

    // todo: убрать отладочный вывод
    // каждый поток выводит свою часть массива(пока через мьютекс)
    pthread_mutex_lock(&gate->mutex);
    std::fprintf(stdout, "thread = %d\n", thread_number);
    for (int i = start; i < end; i++)
    {
        std::fprintf(stdout, "%6.3lf ", array[i]);
    }
    std::fprintf(stdout, "\n");
    pthread_mutex_unlock(&gate->mutex);


    return 0;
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
        return 0;
    }

    if (!((std::sscanf(argv[1], "%d", &threads_count) == 1)
       && (std::sscanf(argv[2], "%d", &array_length) == 1)))
    {
        std::fprintf(stderr, "Error: couldn't read arguments\n");
        return -1;
    }

    if (threads_count < 0 || array_length <= 0)
    {
        std::fprintf(stderr, "Error: wrong arguments\n");
        return -1;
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
        return 1;
    }

    // инициализируем барьер
    if (pthread_barrier_init(&barrier, 0, threads_count) != 0)
    {
        delete[] threads;
        delete[] args;
        delete[] array;
        std::fprintf(stderr, "Error: couldn't init barrier\n");
        return 1;
    }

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

        int count = (array_length > 3 ? array_length - 3 : 0);

        args[i].o_start = (count * i) / threads_count;
        args[i].o_end  = (count * (i + 1)) / threads_count;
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
        pthread_mutex_destroy(&gate.mutex);

        delete[] args;
        delete[] threads;
        delete[] array;

        return 1;
    }

    // ждем окончания работы всех потоков
    for (int i = 1; i < threads_count; i++)
        pthread_join(*(threads + i), 0);

    if (status == STATUS::Finished)
    {
        std::fprintf(stdout, "here should be result\n");
    }
    else if (status == STATUS::EmptySeq)
        std::fprintf(stdout, "%d\n", 0);
    else
        std::fprintf(stdout, "Error: something wrong\n");

    // с уважением выходим из программы
    pthread_barrier_destroy(&barrier);
    pthread_mutex_destroy(&gate.mutex);

    delete[] args;
    delete[] threads;
    delete[] array;

    return 0;
}
