#include <cstdio>
#include <cmath>
#include <pthread.h>

class Args
{
    public:
        int g_threads_count = 0;
        int o_thread_number = 0;
        char* o_file_name = 0;
        int o_count = 0;
        bool o_is_okay = 0;
};


// -1 не может открыть файл
// -2 не можем прочитать элемент
// -3 не смогли дочитать элементы
int count_loc_max(char* file_name, int* count)
{
    if (file_name == 0 || count == 0)
        return -1;

    std::FILE* fi = std::fopen(file_name, "r");
    if (fi == nullptr)
        return -1;
 
    int length = 0;
    double prev = 0.;
    double curr = 0.;
    double next = 0.;    
    *count = 0;

    if (std::fscanf(fi, "%lf", &prev) == 1)
    {
        length++;
        if (!std::isfinite(prev) || std::isnan(prev))
        {
            std::fclose(fi);
            return -2;
        }
    }
    else
    {
        char c = 0;
        if ((std::fscanf(fi, " %c", &c) == EOF) && !std::ferror(fi))
        {
            std::fclose(fi);
            return 0;
        }
        std::fclose(fi);
        return -2;
    }
    
    if (std::fscanf(fi, "%lf", &curr) == 1)
    {
        if (!std::isfinite(curr) || std::isnan(curr))
        {
            std::fclose(fi);
            return -2;
        }
        length++;
    }
    else
    {
        char c = 0;
        if ((std::fscanf(fi, " %c", &c) == EOF) && !std::ferror(fi))
        {
            std::fclose(fi);
            return 0;
        }
        std::fclose(fi);
        return -2;
    }

    while (std::fscanf(fi, "%lf", &next) == 1)
    {
        if (!std::isfinite(next) || std::isnan(next))
        {
            std::fclose(fi);
            return -2;
        }

        if (curr > prev && curr > next)
            (*count)++;
        
        prev = curr;
        curr = next;
    }

    char c;
    bool flag = (std::fscanf(fi, " %c", &c) == EOF) && !std::ferror(fi);
    std::fclose(fi);    

    if (!flag)
        return -3;

    return 0;
}

void* thread_function(void* _arg)
{
    Args* arg = (Args*)_arg;

    arg->o_is_okay = (count_loc_max(arg->o_file_name, &arg->o_count) == 0);

    return 0;
}


int main(int argc, char** argv)
{
    int total_count = 0;
    int threads_count = 0;
    Args* args = 0;
    pthread_t* threads = 0;
    bool okay = 0;

    if (argc == 1)
    {
        std::fprintf(stderr, "%d\n", 0);
        return 0;
    }

    threads_count = argc - 1;
    args = new Args[threads_count];
    threads = new pthread_t[threads_count];

    // инициализируем аргументы
    for (int i = 0; i < threads_count; i++)
    {
        args[i].g_threads_count = threads_count;
        args[i].o_thread_number = i;
        args[i].o_file_name = argv[i + 1];
    }


    for (int i = 1; i < threads_count; i++)
    {
        if (pthread_create(threads + i, 0, thread_function, args + i) != 0)
        {
            std::fprintf(stderr, "Error: couldn't create thread\n");

            for (int t = 1; t < i; t++)
                pthread_join(*(threads + t), 0);

            delete[] threads;
            delete[] args;
            return 1;
        }

    }
    thread_function(args + 0);


    for (int i = 1; i < threads_count; i++)
        pthread_join(*(threads + i), 0);

    okay = 1;
    for (int i = 0; i < threads_count; i++)
        okay = okay && (args + i)->o_is_okay;

    if (okay)
    {
        // собираем результат
        for (int i = 0; i < threads_count; i++)
            total_count += args[i].o_count;
        std::fprintf(stdout, "%d\n", total_count);
    }
    else
    {
        std::fprintf(stderr, "Error: invalid input data\n");
    }

    delete[] args;
    delete[] threads;

    return 0;
}