<<<<<<< HEAD
#include <utils/hello.h>
=======
#include "worker.h"
>>>>>>> origin/avanzes_worker

int main(int argc, char* argv[]) {
    procesar_argumentos(argc, argv);
    
    iniciar_worker(archivo_config);
    
    conectar_al_storage();

    memoria_inicializar();
    
    conectar_al_master();

    procesar_mensajes_master();
    
    log_info(worker_logger, "Worker finalizando");
    
    return 0;
}
