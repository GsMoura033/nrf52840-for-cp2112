# nice!nano CP2112 Bridge

Ponte **USB HID ↔ I²C/SMBus** experimental para o **nice!nano / nRF52840**. Implementa um subconjunto do protocolo CP2112 para conectar um computador a periféricos de bancada. O projeto tem duas variantes, uma com barramento físico e outra com um periférico de teste em RAM.

**Comece pelo simulador.** Ele permite testar a interface USB no computador sem ligar nenhum dispositivo a SDA ou SCL. Para a primeira ligação física, veja o [roteiro de bancada](docs/bancada.md).

## O que foi implementado

- Leitura, escrita e leitura combinada com **repeated START**.
- Relatórios HID de configuração, status, resposta automática e resposta por solicitação.
- Até **61 bytes por escrita**, **512 bytes por leitura** e até **16 bytes** na fase de escrita de uma leitura combinada.
- Endereços I²C de 7 bits de `0x08` a `0x77` e velocidades de **100 kHz** ou **400 kHz**.
- Interface serial USB de serviço para acesso ao bootloader. O tráfego CP2112 passa pelo **HID**, mesmo quando o Windows também atribui uma porta COM.

É uma implementação parcial. As funções de GPIO, PROM, endereço escravo próprio e reset do adaptador pelo protocolo CP2112 ficam fora do escopo. **Cancel Transfer** limpa a transferência pendente no protocolo após o limite de espera da operação física. O firmware não reproduz o mecanismo de tentativas automáticas do chip.

## Hardware e pinagem

Placa alvo: nice!nano ou placa compatível cuja pinagem e bootloader tenham sido verificados. O teste foi feito num nRF52840 cujo bootloader se identifica como `nRF52840-nicenano`, UF2 0.6.0, SoftDevice S140 6.1.1. O firmware ocupa a região de aplicação a partir de `0x26000`. O perfil Feather usado no PlatformIO fornece o ambiente de compilação para o mesmo SoC. Os pinos reais são definidos separadamente no código.

- **SDA** fica em `P0.17`.
- **SCL** fica em `P0.20`.
- **GND** é a referência comum com o periférico.

Alimente o nice!nano pelo USB. As linhas são de dreno aberto e precisam de pull-ups adequados ao barramento. Confira a tensão lógica do alvo antes de conectar. Para uma bateria, mantenha o positivo do pack fora da ligação ao nice!nano.

## Compilar e gerar o UF2

Instale [Python 3](https://www.python.org/downloads/) e o [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html). Execute os comandos na raiz do repositório:

```sh
python tools/build_uf2.py sim
python tools/build_uf2.py bench
```

O script compila e salva os arquivos verificados em `dist/`:

- `nice-nano-cp2112-sim.uf2` roda o simulador, com uma memória em RAM no endereço I²C `0x50`.
- `nice-nano-cp2112-bench.uf2` usa o barramento físico.

Se o PlatformIO estiver disponível apenas no terminal do VS Code, execute ali ou passe `--pio CAMINHO_DO_PIO`. O script só gera o arquivo. Para compilar sem gerar o UF2, use `pio run -e nicenano_cp2112_sim` ou `pio run -e nicenano_cp2112`.

### Identidade USB

A configuração pública usa `1209:0001` no simulador e `1209:0002` na ponte física. Esses IDs do pid.codes **são reservados a testes privados, não são exclusivos do projeto e não podem ser usados em dispositivos redistribuídos, fabricados ou vendidos**. Use um VID/PID autorizado para sua distribuição. [PID de teste do simulador](https://pid.codes/1209/0001/) · [PID de teste da ponte física](https://pid.codes/1209/0002/) · [Política de VID da USB-IF](https://usb.org/usb-if-policy-regarding-vendor-id-numbers-vids)

Para compilar com sua identidade autorizada, passe as duas macros juntas. Exemplo em PowerShell, com valores de teste apenas para demonstrar a sintaxe:

```powershell
$env:PLATFORMIO_BUILD_SRC_FLAGS = "-DCP2112_USB_VID=0x1209 -DCP2112_USB_PID=0x0001"
python tools/build_uf2.py sim
Remove-Item Env:PLATFORMIO_BUILD_SRC_FLAGS
```

Aplicativos que filtram o VID/PID de um CP2112 original podem não oferecer a ponte com os IDs de teste. A identidade USB e a compatibilidade dos relatórios HID são verificações distintas.

## Carregar na placa

1. Desconecte o alvo de SDA/SCL e mantenha o nice!nano alimentado somente pelo USB.
2. Pressione **RESET duas vezes**. Confirme o modelo e o bootloader em `INFO_UF2.TXT` da unidade UF2.
3. Se houver um `CURRENT.UF2`, salve uma cópia fora da unidade antes de gravar e guarde também o UF2 original do seu projeto, se estiver disponível.
4. Copie o UF2 escolhido para a raiz da unidade e espere a placa reiniciar. A letra da unidade e a porta COM podem mudar.

Para voltar ao firmware anterior, entre novamente no bootloader e use o UF2 original daquela placa. Este projeto gera somente um UF2 de aplicação e não atualiza o bootloader.

## Validação

- **Windows e simulador:** foram confirmados enumeração HID, consulta de configuração, escrita e leitura de volta, leitura direta, NACK, rejeição de tamanhos inválidos e recebimento de 512 bytes em múltiplos relatórios.
- **DJI Battery Killer 0.5 beta 2:** uma compilação anterior de bancada, com o VID/PID original do CP2112 para o teste de interoperabilidade, foi listada pelo programa e abriu com `HID_SMBUS_SUCCESS`. O programa leu a configuração da ponte a 100 kHz. Essa verificação foi feita sem bateria. O resultado não valida o reconhecimento com os IDs públicos de teste.
- **Barramento físico e bateria:** a confirmação elétrica, a leitura de um periférico físico e a compatibilidade com uma revisão específica de BMS continuam pendentes.

Para repetir a validação do simulador, carregue o UF2 `sim` e rode:

```sh
python -m pip install hidapi
python tools/verify_simulator.py
```

O verificador exige que exatamente um simulador com a identificação esperada esteja presente. Ele grava e lê apenas a memória em RAM dessa variante. Veja o [roteiro de bancada](docs/bancada.md) para testar uma EEPROM física e interpretar falhas de comunicação.

## Referências

- [Silicon Labs AN495, formato dos relatórios HID do CP2112](https://www.silabs.com/documents/public/application-notes/an495-cp2112-interface-specification.pdf)
- [Silicon Labs AN496, API do CP2112 para o computador](https://www.silabs.com/documents/public/application-notes/an496-hid-usb-to-smbus-api-specification.pdf#page=2)
- [Pinagem e esquema do nice!nano](https://nicekeyboards.com/docs/nice-nano/pinout-schematic/)
- [Nordic nRF52840, periférico TWIM](https://docs.nordicsemi.com/r/bundle/ps_nrf52840/page/twim.html?section=topic)

Projeto independente, sem afiliação ou certificação da DJI ou da Silicon Labs. Nenhum executável do DJI Battery Killer, DLL de terceiros ou backup de firmware pessoal integra este repositório.

## Licença

O código e a documentação deste repositório estão sob a [licença MIT](LICENSE). As dependências mantêm as suas próprias licenças.
