#include "worker.h"

int main(int argc, char* argv[]) {
    procesar_argumentos(argc, argv);

    iniciar_worker(archivo_config);

    conectar_al_storage();

    memoria_inicializar();

    // Conectar ambos sockets al Master
    conectar_al_master();           // Socket DISPATCH (para EJECUTAR_QUERY)
    conectar_al_master_interrupt(); // Socket INTERRUPT (para DESALOJAR_QUERY y AVISO_FINALIZACION)

    // Crear hilo para escuchar interrupciones
    pthread_t hilo_interrupciones;
    if (pthread_create(&hilo_interrupciones, NULL, hilo_procesar_interrupciones_master, NULL) != 0) {
        log_error(worker_logger, "Error al crear hilo de interrupciones");
        return EXIT_FAILURE;
    }

    log_info(worker_logger, "Hilo de interrupciones creado exitosamente");

    // Hilo principal: procesar mensajes de EJECUTAR_QUERY (bloqueante)
    procesar_mensajes_master();

    log_info(worker_logger, "Worker finalizando");

    return 0;
}
