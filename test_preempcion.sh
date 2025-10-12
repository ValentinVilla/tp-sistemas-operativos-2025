#!/bin/bash

# Script de prueba para preempción Master-Worker
# Uso: ./test_preempcion.sh

echo "=== PRUEBA DE PREEMPCIÓN ==="
echo "Asegurate que Master y Worker estén corriendo..."
echo

echo "1. Enviando Query con BAJA prioridad (5)..."
cd query_control
./bin/query_control qc.config query1.query 5 &
QC1_PID=$!

echo "   - Query 1 enviada (PID: $QC1_PID)"
echo "   - Esperando 2 segundos..."
sleep 2

echo
echo "2. Enviando Query con ALTA prioridad (1) - debería desalojar..."
./bin/query_control qc.config query2.query 1 &
QC2_PID=$!

echo "   - Query 2 enviada (PID: $QC2_PID)"
echo

echo "3. Esperando a que terminen..."
wait $QC1_PID
echo "   - Query 1 (prioridad 5) terminó"

wait $QC2_PID
echo "   - Query 2 (prioridad 1) terminó"

echo
echo "=== PRUEBA COMPLETADA ==="
echo "Revisa los logs para verificar:"
echo "- Query 0 (prioridad 5) fue desalojada"
echo "- Query 1 (prioridad 1) se ejecutó primero"  
echo "- Query 0 se reanudó después"