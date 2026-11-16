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

bool is_fibb(double prev, double curr, double next)
{
    return is_equal(prev + curr, next);
}


class Args
{
    public:
        int g_threads_count = 0;
        int o_thread_number = 0;

        char* o_file_name = 0;

        std::size_t o_length = 0;  // количество элементов в последовательности, написанных в этом файле
        double o_first[2] = {};
        double o_last[2] = {};  // последнее число хранится первым
        
        double o_sum = 0;
        std::size_t o_fibb_amount = 0;
        std::size_t o_result = 0; // число элементов последовательности в файле, больших арифм. среднего

        double* g_average = 0;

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
    char* file_name = args->o_file_name;
    std::size_t& length = args->o_length;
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
        // находим длину подпоследовательности, лежащей в файле
        double value;
        int scan_status;

        while ((scan_status = std::fscanf(file, "%lf", &value)) == 1)
        {
            if (std::isinf(value) || std::isnan(value))
            {
                args->o_status = STATUS::ErrorReadData;
                break;
            }

            // заполняем крайние элементы подпоследовательности
            if (length < 2)
                args->o_first[length] = value;

            args->o_last[1] = args->o_last[0];
            args->o_last[0] = value;
            length++;
        }

        if (scan_status != EOF || std::ferror(file))
            args->o_status = STATUS::ErrorReadData;

        std::fclose(file);
    }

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

    // заново обходим файл и теперь считаем число последовательных элементов послед. Фиббоначи и их сумму
    file = std::fopen(file_name, "r");
    if (file == 0)
        args->o_status = STATUS::ErrorOpenFile;
    else
    {
        double before[2], 
               after[2];
        std::size_t before_count = 0, 
                    after_count = 0;

        // для проверки стыков ищем до двух чисел с каждой стороны файла
        if (length > 0)
        {
            Args* all_args = args - thread_number;

            // это подпоследовательности находятся слева
            for (int t = thread_number - 1; t >= 0 && before_count < 2; t--)
            {
                Args& neighbor = all_args[t];

                // скипаем пустые файлы
                if (neighbor.o_length == 0)
                    continue;

                before[before_count] = neighbor.o_last[0];
                before_count++;

                if (before_count < 2 && neighbor.o_length > 1)
                {
                    before[before_count] = neighbor.o_last[1];
                    before_count++;
                }
            }

            // эти подпоследовательности находятся српва
            for (int t = thread_number + 1; t < threads_count && after_count < 2; t++)
            {
                Args& neighbor = all_args[t];

                // скипаем пустые файлы
                if (neighbor.o_length == 0)
                    continue;

                after[after_count] = neighbor.o_first[0];
                after_count++;

                if (after_count < 2 && neighbor.o_length > 1)
                {
                    after[after_count] = neighbor.o_first[1];
                    after_count++;
                }
            }
        }

        int counted = 0; // число уже учтенных элементов в начале тройки
        double prev = 0, curr = 0, next;
        std::size_t file_end = before_count + length;

        for (std::size_t i = 0; i < file_end + after_count; i++)
        {
            // окуда берем след. элемент
            if (i < before_count)
                next = before[before_count - i - 1];
            else if (i >= file_end)
                next = after[i - file_end];
            else if (std::fscanf(file, "%lf", &next) != 1 || !std::isfinite(next))
            {
                args->o_status = STATUS::ErrorReadData;
                break;
            }

            // i >= 2 значит, что минимально необходимое для сравнения число элементов
            if (i >= 2 && is_fibb(prev, curr, next))
            {
                if (counted == 0
                 && i - 2 >= before_count
                 && i - 2 < file_end)
                {
                    args->o_sum += prev;
                    args->o_fibb_amount++;
                }

                if (counted < 2
                 && i - 1 >= before_count
                 && i - 1 < file_end)
                {
                    args->o_sum += curr;
                    args->o_fibb_amount++;
                }

                if (i >= before_count
                 && i < file_end)
                {
                    args->o_fibb_amount++;
                    args->o_sum += next;
                }

                counted = 2;
            }
            else if (counted > 0)
                counted--;

            prev = curr;
            curr = next;
        }

        if (args->o_status == STATUS::Ok
        && (std::fscanf(file, "%lf", &next) != EOF || std::ferror(file)))
            args->o_status = STATUS::ErrorReadData;

        std::fclose(file);
    }

    pthread_barrier_wait(barrier);

    // основной поток (0) проверяет ошибки повторного чтения
    if (thread_number == 0)
        for (int i = 0; i < threads_count; i++)
            if (args[i].o_status != STATUS::Ok)
            {
                *args->g_status = args[i].o_status;
                break;
            }

    // считаем среднее элементов Фиббоначи
    pthread_barrier_wait(barrier);

    if (thread_number == 0 && *args->g_status == STATUS::Ok)
    {
        for (int i = 1; i < threads_count; i++)
        {
            args[0].o_sum         += args[i].o_sum;
            args[0].o_fibb_amount += args[i].o_fibb_amount;
        }
     
        if (args[0].o_fibb_amount != 0)
            *args[0].g_average = args[0].o_sum / args[0].o_fibb_amount;
        else
            *args[0].g_status = STATUS::EmptySeq; // если отстутсвуют элементы фиббоначи
    }

    pthread_barrier_wait(barrier);

    // выходим при ошибке или если троек не найдено
    if (*args->g_status != STATUS::Ok)
        return 0;

    // нужно опять открыть файл и посчитать число нужных элементов
    // опять открываем файл и проверяем
    file = 0;
    file = std::fopen(file_name, "r");
    if (file == 0)
        args->o_status = STATUS::ErrorOpenFile;
    else
    {
        double value;
        int scan_status;

        while ((scan_status = std::fscanf(file, "%lf", &value)) == 1)
        {
            if (std::isinf(value) || std::isnan(value))
            {
                args->o_status = STATUS::ErrorReadData;
                break;
            }

            if (value > *args->g_average)
                args->o_result++;
        }

        if (scan_status != EOF || std::ferror(file))
            args->o_status = STATUS::ErrorReadData;

        std::fclose(file);
    }

    pthread_barrier_wait(barrier);

    // теперь используем мьютекс для заполнения результата
    if (thread_number != 0)
    {
        pthread_mutex_lock(&gate->mutex);
            (args - thread_number)->o_result += args->o_result;
        pthread_mutex_unlock(&gate->mutex);
    }
    else // нулевой проверяет на ошибки (вдруг что-то случилось с файлом)
    {
        for (int i = 0; i < threads_count; i++)
            if (args[i].o_status != STATUS::Ok)
            {
                *args->g_status = args[i].o_status;
                break;
            }

        if (*args->g_status == STATUS::Ok)
            *args->g_status = STATUS::Finished;
    }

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
    double global_average = 0.;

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
        args[i].g_status        = &status;
        args[i].g_gate          = &gate;
        args[i].g_average       = &global_average;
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

    if (status == STATUS::Finished)
        std::fprintf(stdout, "%zu\n", args[0].o_result);
    else if (status == STATUS::EmptySeq)
        std::fprintf(stdout, "%d\n", 0);
    else
        std::fprintf(stdout, "Error: something wrong\n");

    // с уважением выходим из программы
    pthread_barrier_destroy(&barrier);
    pthread_mutex_destroy(&gate.mutex);

    delete[] args;
    delete[] threads;

    return 0;
}
