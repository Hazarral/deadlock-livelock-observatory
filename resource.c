#include <resource.h>
#include <constants.h>
#include <stdlib.h>

Resource* create_resource(int id) {
    //Create a resource pointer safely with initial owner_thread_id = UNINITIALIZED_OWNER_ID
    Resource* resource = malloc(sizeof(Resource));

    if (resource == NULL) {
        return NULL;
    }

    resource->resource_id = id;
    resource->owner_thread_id = UNINITIALIZED_OWNER_ID;

    //Failed to create mutex, safely free the allocated memory
    if (pthread_mutex_init(&resource->mutex, NULL) != 0) {
        //Freeing memory can never fail in normal situation
        //If it fails, something is terribly wrong with the program or hardware
        free(resource);
        return NULL;
    }

    return resource;
}

void destroy_resource(Resource* resource) {
    //freeing memory can never fail in normal situation
    //if it fails, something is terribly wrong with the program or hardware
    if (resource == NULL) {
        //Safe to do free(NULL), but the mutex needs handling
        return;
    } 

    pthread_mutex_destroy(&(resource->mutex));
    free(resource);
}

void lock(Resource* resource) {
    //A thread must acquire a mutex and lock before doing any work
    //It is basically preventing anyone else from accessing during work
    pthread_mutex_lock(&(resource->mutex));
}

void unlock(Resource* resource) {
    //After work, a thread must unlock and return access to the resource
    pthread_mutex_unlock(&(resource->mutex));
}