<<<<<<< HEAD
#include <utils/hello.h>
=======
#include "storage.h"
#include "fs_init.h"
>>>>>>> origin/avanzes_worker

int main(int argc, char* argv[]) {
    if (argc < 2) {
        printf("Uso: %s [archivo_config]\n", argv[0]);
        return EXIT_FAILURE;
    }

    iniciar_storage(argv[1]);
    
    char* fresh_start = config_get_string_value(storage_config, "FRESH_START");
    inicializar_filesystem(fresh_start);
    

    esperar_conexiones();
    
    return 0;
}
