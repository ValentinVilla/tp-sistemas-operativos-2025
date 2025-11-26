#include "master.h"

int main(int argc, char *argv[])
{
    if (argc < 2) {
        printf("Uso: %s [archivo_config]\n", argv[0]);
        return EXIT_FAILURE;
    }

    iniciar_master(argv[1]);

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