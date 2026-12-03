#ifndef HEADERS_AND_DEFINES_H
#define HEADERS_AND_DEFINES_H

#define MACHINE_EPS 1.11e-16

// сами потоки
#include <pthread.h>
// (инвалидное яблоко не имеет реализацию барьеров)
#ifdef __APPLE__
    #include "./pthread_barrier_t.h"
#endif

// стандартные хедеры
#include <new>
#include <algorithm>
#include <cstdio>
#include <cmath>
#include <time.h>

#endif
