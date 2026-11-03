#ifndef RESOURCE_H
#define RESOURCE_H

#include <pthread.h>

//owner_thread_id is supplied by the managers later

typedef struct {
    int resource_id;
    pthread_mutex_t mutex;
    int owner_thread_id;
} Resource;

Resource* create_resource(int id);
void destroy_resource(Resource* resource);
void lock(Resource* resource);
void unlock(Resource* resource);

#endif // RESOURCE_H