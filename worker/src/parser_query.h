#ifndef PARSER_QUERY_H_
#define PARSER_QUERY_H_

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <utils/utils.h>

// ESTRUCTURAS
typedef enum {
    INST_CREATE,
    INST_TRUNCATE,
    INST_WRITE,
    INST_READ,
    INST_TAG,
    INST_COMMIT,
    INST_FLUSH,
    INST_DELETE,
    INST_END,
    INST_UNKNOWN
} tipo_instruccion_t;

typedef struct {
    tipo_instruccion_t tipo;
    char* file_tag;          // esto es File:Tag
    char* file_tag_destino;  // Para TAG
    int direccion_base;      // Para WRITE/READ
    int tamanio;              // Para TRUNCATE/READ
    char* contenido;         // Para WRITE
} instruccion_t;

// FUNCIONES DEL PARSER
char** cargar_archivo_query(char* path_queries, char* nombre_archivo, int* total_lineas);
instruccion_t parsear_instruccion(char* linea);
void liberar_instruccion(instruccion_t* inst);

#endif