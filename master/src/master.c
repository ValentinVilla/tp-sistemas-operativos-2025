#include "master.h"

int main(int argc, char *argv[])
{
    iniciar_master("master.config");

    socket_servidor = iniciar_servidor(master_logger, "Master Server", PUERTO_ESCUCHA);

    pthread_t hilo_espera_query;

    pthread_create(&hilo_espera_query, NULL, (void *)esperar_conexion, NULL);
    pthread_join(hilo_espera_query,NULL);

    return 0;
}

