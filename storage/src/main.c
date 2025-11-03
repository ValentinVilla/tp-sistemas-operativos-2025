#include "storage.h"
#include "fs_init.h"
/*
void test(){
    printf("Iniciando pruebas del sistema de archivos...\n");
    crear_archivo_en_files("archivo2", "tag1", "hardlink1");
    printf("Archivo creado con exito.\n");
    listar_archivos_y_tags();

    const char data[] = "AA"; // Datos a escribir
    size_t dataSize = sizeof(data) - 1; // tamanio de los datos (sin incluir el terminador nulo)
    size_t byteStart = 1; // Segundo byte (índice 1)
    size_t length = 2; // Longitud de los datos a escribir

    if (modificar_archivo_fisico(1, data, dataSize, byteStart, length)) {
        printf("Datos escritos correctamente en el bloque 1.\n");
    } else {
        printf("Error al escribir datos en el bloque 1.\n");
    }

}
*/

int main(int argc, char* argv[]) {
    if (argc < 2) {
        printf("Uso: %s [archivo_config]\n", argv[0]);
        return EXIT_FAILURE;
    }

    iniciar_storage(argv[1]);
    
    char* fresh_start = config_get_string_value(storage_config, "FRESH_START");
    inicializar_filesystem(fresh_start);
    const char *fileName = "Archivo1";
    const char *tagName = "Tag1";
    //const char *hardlinkName = "Hard1";
    crear_archivo_en_files(1, fileName, tagName);
    //esperar_conexiones();
    //truncar_file_tag(1, fileName, tagName, 2048);
    crear_archivo_en_files(1, "Archivo2", "Tag1");
    truncar_file_tag(1, "Archivo2", "Tag1", 1024);
    truncar_file_tag(1, "initial_file", "BASE", 1024);
    commit_tag(1, "initial_file", "BASE");
    commit_tag(1, "Archivo2", "Tag1");

    //ag_file(1, "initial_file", "BASE", "Tag2");
    
    return 0;
}
