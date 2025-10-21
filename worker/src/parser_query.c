#include "parser_query.h"

extern t_log* worker_logger;

char** cargar_archivo_query(char* path_queries, char* nombre_archivo, int* total_lineas) {
    // Construir path completo
    char path_completo[512];
    snprintf(path_completo, sizeof(path_completo), "%s/%s", path_queries, nombre_archivo);
    
    FILE* archivo = fopen(path_completo, "r");
    if (archivo == NULL) {
        log_error(worker_logger, "Error al abrir archivo: %s", path_completo);
        return NULL;
    }
    
    // Contar líneas
    char buffer[512];
    int lineas = 0;
    while (fgets(buffer, sizeof(buffer), archivo)) {
        lineas++;
    }
    
    if (lineas == 0) {
        fclose(archivo);
        return NULL;
    }
    
    // Asignar memoria para líneas
    char** resultado = malloc(lineas * sizeof(char*));
    
    // Volver al inicio del archivo
    rewind(archivo);
    
    // Leer líneas
    int i = 0;
    while (fgets(buffer, sizeof(buffer), archivo) && i < lineas) {
        // Remover salto de línea
        buffer[strcspn(buffer, "\n")] = 0;
        resultado[i] = strdup(buffer);
        i++;
    }
    
    fclose(archivo);
    *total_lineas = lineas;
    return resultado;
}

instruccion_t parsear_instruccion(char* linea) {
    instruccion_t inst = {0}; //{0} quiere decri que inicializamos todo en 0
    char* copia = strdup(linea); //hacemos una copia de la cadean ORIGINAL
    char* token = strtok(copia, " "); //reemplazo el pprimer espacio por \0 y me devuelve un puntero que apunta a la la primer palabra que es la instruccion

    if (token == NULL) {
        inst.tipo = INST_UNKNOWN;
        free(copia);
        return inst;
    }
    
    if (strcmp(token, "CREATE") == 0) {
        inst.tipo = INST_CREATE;
        token = strtok(NULL, " ");
        if (token) inst.file_tag = strdup(token);
    }
    else if (strcmp(token, "TRUNCATE") == 0) {
        inst.tipo = INST_TRUNCATE;
        token = strtok(NULL, " "); //continua desde donde quedo, puntero al primer parametro
        if (token) inst.file_tag = strdup(token);
        token = strtok(NULL, " ");//continua desde donde quedo, puntero al segundo parametro
        if (token) inst.tamanio = atoi(token);
    }
    else if (strcmp(token, "WRITE") == 0) {
        inst.tipo = INST_WRITE;
        token = strtok(NULL, " ");
        if (token) inst.file_tag = strdup(token);
        token = strtok(NULL, " ");
        if (token) inst.direccion_base = atoi(token);
        token = strtok(NULL, " ");
        if (token) inst.contenido = strdup(token);
    }
    else if (strcmp(token, "READ") == 0) {
        inst.tipo = INST_READ;
        token = strtok(NULL, " ");
        if (token) inst.file_tag = strdup(token);
        token = strtok(NULL, " ");
        if (token) inst.direccion_base = atoi(token);
        token = strtok(NULL, " ");
        if (token) inst.tamanio = atoi(token);
    }
    else if (strcmp(token, "TAG") == 0) {
        inst.tipo = INST_TAG;
        token = strtok(NULL, " ");
        if (token) inst.file_tag = strdup(token);
        token = strtok(NULL, " ");
        if (token) inst.file_tag_destino = strdup(token);
    }
    else if (strcmp(token, "COMMIT") == 0) {
        inst.tipo = INST_COMMIT;
        token = strtok(NULL, " ");
        if (token) inst.file_tag = strdup(token);
    }
    else if (strcmp(token, "FLUSH") == 0) {
        inst.tipo = INST_FLUSH;
        token = strtok(NULL, " ");
        if (token) inst.file_tag = strdup(token);
    }
    else if (strcmp(token, "DELETE") == 0) {
        inst.tipo = INST_DELETE;
        token = strtok(NULL, " ");
        if (token) inst.file_tag = strdup(token);
    }
    else if (strcmp(token, "END") == 0) {
        inst.tipo = INST_END;
    }
    else {
        inst.tipo = INST_UNKNOWN;
    }
    
    free(copia);
    return inst;
}

void liberar_instruccion(instruccion_t* inst) {
    if (inst->file_tag) free(inst->file_tag);
    if (inst->file_tag_destino) free(inst->file_tag_destino);
    if (inst->contenido) free(inst->contenido);
}