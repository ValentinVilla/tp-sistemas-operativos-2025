#include "master.h"

int main(int argc, char *argv[])
{
    iniciar_master("master.config");

    socket_servidor = iniciar_servidor(master_logger, "Master Server", PUERTO_ESCUCHA);

    pthread_t hilo_espera_query;
    pthread_t hilo_aging_thread;

    pthread_create(&hilo_espera_query, NULL, (void *)esperar_conexion, NULL);
    
    // Iniciar hilo de aging solo si el algoritmo es de prioridades
    if (strcmp(ALGORITMO_PLANIFICACION, "PRIORIDADES") == 0) {
        pthread_create(&hilo_aging_thread, NULL, hilo_aging, NULL);
        pthread_detach(hilo_aging_thread);
    }
    
    pthread_join(hilo_espera_query,NULL);

    return 0;
}

