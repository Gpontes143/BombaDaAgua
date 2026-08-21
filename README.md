#  IoT Automated Irrigation & Monitoring System

Um sistema de IoT embarcado em um **ESP32** desenvolvido em C++ para monitoramento ambiental e controle automático de irrigação. O projeto coleta dados de temperatura, umidade do ar e umidade do solo, publicando os resultados em tempo real via **MQTT**.

##  Destaques Técnicos e Arquitetura

O projeto contem:
*   **Multithreading com FreeRTOS:** A lógica de rede/MQTT e a leitura de sensores rodam de forma isolada em tarefas diferentes (`Tasks` e `Queues`), impedindo que falhas de conexão bloqueiem o acionamento dos atuadores.
*   **Alta Disponibilidade de Rede:** Implementação de um sistema de *round-robin* e *fallback* automático. Se o ESP32 perder a conexão, ele tentará rotacionar entre até 3 redes Wi-Fi diferentes antes de aplicar um *cooldown*.
*   **Controle de Estado e Segurança (Timeout):** A bomba de água é acionada automaticamente através da leitura analógica do solo. Uma trava de segurança via software garante que a bomba desligue sozinha após 10 segundos, prevenindo inundações em caso de falha do sensor ou falta de água.
*   **Eficiência de Dados:** Serialização de dados otimizada com `ArduinoJson`, calculando internamente o tempo de atividade e o consumo estimado de energia (Wh) do microcontrolador.

##  Hardware Utilizado

*   **Microcontrolador:** ESP32
*   **Sensores:**
    *   DHT22 (Temperatura e Umidade do Ar)
    *   Sensor Analógico de Umidade do Solo
*   **Atuadores:** Módulo Relé de 1 Canal (Para acionamento da bomba d'água 5V/12V)

##  Estrutura do Payload MQTT

Os dados são processados localmente e enviados para o Broker MQTT no seguinte formato JSON:

```json
{
  "timestamp": 12450,
  "temperatura_dht": 24.5,
  "umidade_dht": 60.2,
  "umidade_solo": 45,
  "bomba_state": 1,
  "potencia_esp_w": 0.792,
  "energia_esp_wh": 2.73
}
