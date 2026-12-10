# Roteiro de bancada

[Voltar ao README](../README.md)

Use o firmware **bench** para validar a interface física. O firmware **sim** é destinado ao teste USB e devolve dados de uma memória em RAM.

## 1. Validar a ponte no Windows

Conecte apenas o nice!nano ao USB. Selecione `NN-CP2112-BUS` no aplicativo compatível, quando disponível, e abra a conexão. A confirmação observada no DJI Battery Killer foi `HidSmbus_Open(): HID_SMBUS_SUCCESS`. **Get SMBus Config** consultou a configuração da ponte, a 100 kHz.

Essa etapa verifica o USB e o protocolo de configuração. Uma listagem vazia, ou a presença apenas da porta COM, merece checagem do VID/PID e da interface HID. Se a aplicação filtrar o identificador do chip original, use o teste HID incluído para validar a variante simulada com os IDs públicos de teste.

## 2. Testar leitura e escrita no barramento físico

Use uma EEPROM **24LC02B** separada, reservada para teste e alimentada a 3,3 V:

- `P0.17` do nice!nano → **SDA** da EEPROM.
- `P0.20` → **SCL** da EEPROM.
- `GND` → **VSS/GND** da EEPROM. O pino **WP** da EEPROM fica em GND para permitir escrita.
- Confirme a presença de pull-ups de SDA e SCL para 3,3 V. Use fios curtos e comece em **100 kHz**.

Se o aplicativo permitir essas operações no modo genérico, use o endereço I²C `0x50` de 7 bits. No campo de endereço de 8 bits do DJI Battery Killer, o valor equivalente é `A0` em hexadecimal. Selecione **Size of Target Address = 1** e desmarque **CRC8** para a EEPROM. Leia uma palavra no endereço `10` hex, anote o original e grave `5AA5` naquele endereço. Aguarde pelo menos **5 ms** e leia a mesma posição novamente. A leitura deve retornar `5AA5`. Restaure o conteúdo anotado se precisar preservar a memória de teste. [Datasheet da 24LC02B](https://ww1.microchip.com/downloads/en/DeviceDoc/24AA02-24LC02B-24FC02-2K-I2C-Serial-EEPROM-20001709M.pdf)

## 3. Registrar uma leitura de diagnóstico

Quando houver um BMS na bancada, confirme a pinagem e a tensão das linhas na unidade física. A orientação dos contatos em uma foto de outra revisão pode diferir. Use apenas SDA, SCL e a referência de terra do alvo. Os terminais positivos de um pack ficam fora da ligação ao nice!nano.

Se o BMS usar o endereço Smart Battery padrão `0x0B`, o campo de endereço de 8 bits do aplicativo recebe `16` em hexadecimal. Comece com **Read Word** para `09` (tensão) ou `16` (status da bateria), de acordo com a documentação do BMS. Salve o valor e o status da transferência. Esses campos servem para diagnóstico e não verificam, sozinhos, se o pack está apto para voo.

O roteiro de gravação acima destina-se à EEPROM de bancada. Este repositório não é um procedimento para alterar o firmware de uma bateria, remover falhas de proteção ou reativar um pack.

## Se o teste falhar

- **O programa vê a ponte, mas a leitura expira:** confirme endereço de 7 versus 8 bits, terra comum, os níveis de SDA/SCL e a presença de pull-ups.
- **A ponte retorna NACK:** confirme que o alvo está alimentado e responde no endereço esperado. Evite interpretar NACK como valor zero de um registrador.
- **O dado da EEPROM não muda:** confira WP, CRC8 desativado, o endereço interno e o tempo de escrita. Volte ao simulador para separar um problema USB de um problema elétrico.
- **O alvo exige outra velocidade ou funções auxiliares:** esta versão trabalha em 100/400 kHz e não emula as saídas GPIO do CP2112. Use uma interface que atenda ao requisito do alvo.
