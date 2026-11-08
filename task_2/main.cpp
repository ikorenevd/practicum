#include "./headers_and_defines.h"

enum STATUS
{
    Finished      =  1,
    Ok            =  0,
    ErrorOpenFile = -1,
    ErrorReadData = -2,
    Abort         = -3
};

struct Gate
{
    public:
        pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
        bool everything_started = 0;
};


class Args
{
    public:
        int g_threads_count = 0;
        int o_thread_number = 0;

        char* o_file_name = 0;

        int o_length = 0;  // количество элементов в последовательности
        double o_min = 0.; // локальный минимум
        // double g_min = 0.; // минимум из минимумов

        pthread_barrier_t* g_barrier = 0;
        int local_result = 0;
        int* g_result = 0; // будем в самом потеке записывать через мьюетксы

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
    char* file_name = args->o_file_name;
    int& length = args->o_length;
    int thread_number = args->o_thread_number;
    int threads_count = args->g_threads_count;

    // ждем пока остальные потоки запустяться
    pthread_mutex_lock(&gate->mutex);
    is_others_okay = gate->everything_started;
    pthread_mutex_unlock(&gate->mutex);

    // проверяем это
    if (!is_others_okay)
        return 0;

    // далее считаем, что успешно зашли
    
    // открывем и проверяем
    FILE* file = std::fopen(file_name, "r");
    if (file == 0)
    {
        args->o_status = STATUS::ErrorOpenFile;
    }
    else
    {
        // считаем и находим минимум
        double el;
        double min;
        int scan_status;
        while ((scan_status = std::fscanf(file, "%lf", &el)) == 1)
        {
            if (std::isinf(el) || std::isnan(el))
            {
                args->o_status = STATUS::ErrorReadData;
                break;
            }
            length++;
            if (length == 1)
            min = el;
            min = std::min(el, min);
        }
        bool flag = scan_status == EOF;
        std::fclose(file);
        if (!flag)
        args->o_status = STATUS::ErrorReadData;
        
        args->o_min = min;
    }

    pthread_barrier_wait(barrier);

    // превый тред проверяет все остальные треды и ищет минимальных элемент среди всех минимумов каждого потока
    if (thread_number == 0)
    {
        bool all_empty = 1;
        double cand;
        // находим вообще есть ли тут элементы и параллеьно ищем ошибки
        for (int i = 0; i < threads_count; i++)
        {
            if ((args + i)->o_status != STATUS::Ok)
            {
                args->o_status == STATUS::Abort;
                break;
            }
            if ((args + i)->o_length != 0)
                cand = (args + i)->o_min;
            all_empty = all_empty && ((args + i)->o_length == 0);
        }

        if (!all_empty && args->o_status == STATUS::Ok)
        {
            for (int i = 0; i < threads_count; i++)
                if ((args + i)->o_length != 0)
                    cand = std::min(cand, (args + i)->o_min);

            // с этого момента локальных минимум = глобальных минимум
            for (int i = 0; i < threads_count; i++)
                (args + i)->o_min = cand;
        }

        // подаем сигнал о выходе
        if (args->o_status == STATUS::Abort)
            for (int i = 1; i < threads_count; i++)
                (args + i)->o_status = STATUS::Abort;
    }

    pthread_barrier_wait(barrier);
    if (args->o_status == STATUS::Abort)
        return 0;

    // заново обходим файл и теперь считаем результат
    file = std::fopen(file_name, "r");
    if (file == 0)
    {
        args->o_status = STATUS::ErrorOpenFile;
    }
    else
    {
        args->local_result = 0;
        double value;
        int scan_status;
        while ((scan_status = std::fscanf(file, "%lf", &value)) == 1)
        {
            if (std::isinf(value) || std::isnan(value))
            {
                args->o_status = STATUS::ErrorReadData;
                break;
            }

            if (value < args->o_min / 2.)
                args->local_result++;
        }
        std::fclose(file);
        if (scan_status != EOF)
            args->o_status = STATUS::ErrorReadData;
    }

    // теперь используем мьютекс для заполнения результата
    if (thread_number != 0)
    {
        pthread_mutex_lock(&gate->mutex);
            (args - thread_number)->local_result += args->local_result;
        pthread_mutex_unlock(&gate->mutex);
    }

    return 0;
}

int main(int argc, char** argv)
{
    int threads_count          = 0;
    pthread_t* threads         = 0;
    Args* args                 = 0;
    int result                 = 0;
    pthread_barrier_t barrier;
    Gate gate;

    if (argc == 1)
    {
        std::fprintf(stdout, "%d\n", 0);
        return 0;
    }

    threads_count = argc - 1; // один файл - один поток, это всегда > 0

    // аллоцируем память
    try
    {
        threads = new pthread_t[threads_count];
        args = new Args[threads_count];
    }
    catch (const std::bad_alloc&)
    {
        if (threads)
            delete[] threads;
        if (args)
            delete[] args;
        std::fprintf(stderr, "Error: cannot allocate memory for threads or args\n");
        return 1;
    }

    // инициализируем барьер
    if (pthread_barrier_init(&barrier, 0, threads_count) != 0)
    {
        delete[] threads;
        delete[] args;
        std::fprintf(stderr, "Error: couldn't init barrier\n");
        return 1;
    }

    // инициализируем аргументы
    for (int i = 0; i < threads_count; i++)
    {
        args[i].g_threads_count = threads_count;
        args[i].o_thread_number = i;
        args[i].o_file_name     = argv[i + 1];
        args[i].g_barrier       = &barrier;
        args[i].g_result        = &result;
        args[i].g_gate          = &gate;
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

        return 1;
    }

    // ждем окончания работы всех потоков
    for (int i = 1; i < threads_count; i++)
        pthread_join(*(threads + i), 0);

    // можно явно вывести, так как подсчет результата считается в функции тредов постепенно
    std::fprintf(stdout, "%d\n", result);

    // с уважением выходим из программы
    pthread_barrier_destroy(&barrier);
    pthread_mutex_destroy(&gate.mutex);

    delete[] args;
    delete[] threads;

    return 0;
}