# NovaStar wall routing

Use the model printed on the processor and check its output cards before choosing a profile. A processor with 20 Ethernet outputs and two matching optical groups still supplies 20 independent chains. Control jacks, loop-throughs, copies and hot backups add no capacity.

## Check the wall

1. Set the cabinet's actual pixel dimensions. Each active cabinet consumes its full width times height on one data chain.
2. Choose the processor, output mode and transport. For a modular chassis, match the installed card type. The profiles assume all output slots are filled with identical cards. Check the last card used against the actual number installed.
3. Compare the per-port, per-card and whole-processor limits. The presets use ordinary 8-bit output at 60 Hz. Enter a lower per-port budget for higher refresh rates, greater bit depth or restricted receiving cards. Check narrow or unusual layouts in VMP or NovaLCT.
4. Confirm the video input format, any required converters, optical modules, fiber grade and redundancy plan. A panel data-chain calculation cannot establish input compatibility, maximum canvas dimensions, link loss or receiver support.

For example, a 192 × 192 cabinet uses 36,864 pixels. A VX1000 Pro port can carry 17 of these cabinets, or 626,688 pixels. The eighteenth would reach 663,552 pixels, so it starts a new chain. A full ten-port unit handles 170 of these cabinets, even though its total pixel budget alone would allow more.

## Processor profiles

| Family | Independent outputs | Planning limits |
| --- | --- | --- |
| VX400 Pro, VX600 Pro, VX1000 Pro, VX2000 Pro | 4, 6, 10, 20 | 650,000 pixels per port. 2.6, 3.9, 6.5 or 13 million pixels per unit. |
| NovaPro UHD Jr | 16 | 10.4 million pixels in video controller mode. Use Copy for OPT 3 and 4. |
| MX20, KU20, MX30 | 6, 6, 10 | 659,722 pixels per 1G port. 3.9, 3.9 or 6.5 million pixels per unit. |
| MX40 Pro | 20 standard, 40 over fiber, or 8 with CVTX in 5G mode | The processor stays at 9 million pixels in each mode. |
| CX40 Pro | 6 | 2,951,200 pixels per 5G port, up to 9 million per unit. |
| MX2000 Pro, MX6000 Pro | 2 or 8 cards | 17,694,720 pixels per card. Each card has 40 logical 1G outputs or 8 logical 5G outputs. Select the actual connector and converter combination. |
| H2, H5, H9, H9 Enhanced, H15, H15 Enhanced, H20 | 2, 3, 5, 10, 10, 16, 20 output slots | Each standard card provides 20 Ethernet chains. The 16+2 variant provides 16. Four independent optical groups provide 32 on the original card or 40 on the Enhanced card. |
| MCTRL4K, MCTRL R5 | 16, 8 | DP/HDMI on the 4K uses the published 8.8 million pixel budget. R5 assumes 3840 × 1080. |
| MCTRL300, 500, 510, 600, 660, 660 Pro, 700, 700 Pro and MSD300/600 | 2, 4 or 6 | The 300 profiles use 1.3 million pixels. Other profiles assume 1920 × 1200 at 60 Hz. The 510 uses its copper outputs. |
| FTSC4000 | 16 | Floor controller preset assumes 3840 × 2160 DP input with copper outputs. Confirm the SFP+ mode separately. |
| TU15 Pro, TU20 Pro, TU4K Pro, TU40 Pro | 4, 6, 20, 20 | Scaled output. On TU4K Pro and TU40 Pro, pixel-to-pixel mode lowers the total budget from 13 million to 8.8 million. |
| MBOX600 Pro, Taurus T/TB players, TCC160 | 1, 2 or 4 | Count active LED outputs only. TCC160 uses Ethernet cascade mode. Check direct HUB drive separately. |

The VX400, VX600, VX1000 and VX16s remain available for existing inventory. The model list covers LED senders and processors that can feed panel chains. An upstream video scaler, HDMI-only player or media server still needs a sender. A direct optical receiving card such as XA100 OPT uses a different topology from the Ethernet panel chains here.

## Pick the fiber equipment

| Converter | How to patch |
| --- | --- |
| CVT10-S/M and CVT10 Pro-S/M | Use one receiver per optical group. An 8b/10b source supplies eight outputs. A 64b/66b source can supply ten. With a copper-only processor, use a matching transmitter and receiver. |
| CVT4K-S/M | Each of the two active optical links supplies eight outputs. Use OPT 1 for 1–8 and add OPT 2 for 9–16. A source with ten channels per optical group needs a different receiver or a pair of converters on its copper outputs. |
| CVT310, CVT320 | Matched pair per 1G chain. Use duplex multimode LC for CVT310, single-mode LC for CVT320. |
| CVT8-5GS, CVT8-5GM | One 40G link supplies up to eight 5G outputs. CX40 Pro uses six. Use matching optics and Cat6A S/FTP for the cabinet links. |
| CVTX, CVTX Pro | In 1G mode one 10G optical input supports up to ten 650,000-pixel chains. The 5G profile requires four active 10G optical inputs and supplies eight chains at 2.95 million pixels each. Select the matching MX40 Pro or MX chassis profile. |

Reserve backup links separately. A CVT10's second optical connection and a CVT4K's backup connections are excluded from the primary chain count.

## References

The [NovaStar download index](https://www.novastar.tech/download/data.html?catid=7&typeid=) lists the controller, processor and converter families. The [December 2026 solutions guide](https://oss.novastar.tech/uploads/2026/12/2026%20New%20Solution%20Brochure%EF%BC%88%E7%94%B5%E5%AD%90%E7%89%88%EF%BC%891214.pdf) covers COEX and CVTX on printed pages 33–36, VX Pro on pages 77–88 and the H chassis selection chart on pages 117–118.

- [COEX comparison](https://www.novastar.tech/product/detail.html?catid=2&id=49), [MX6000 Pro card limits](https://oss.novastar.tech/uploads/2025/09/MX6000-Pro-LED-Display-Controller-User-Manual-V1.5.0.pdf), [MX40 Pro modes](https://oss.novastar.tech/uploads/2024/11/MX40-Pro-LED-Display-Controller-User-Manual-V1.4.2.pdf) and [CX40 Pro 5G limits](https://oss.novastar.tech/uploads/2025/09/CX40-Pro-LED-Display-Controller-User-Manual-V1.5.0.pdf).
- [VX Pro](https://www.novastar.tech/product/detail.html?catid=3&id=34), [NovaPro UHD Jr](https://oss.novastar.tech/uploads/2024/01/NovaPro-UHD-Jr-All-in-One-Controller-Specifications-V1.4.0.pdf), [H chassis](https://www.novastar.tech/product/detail.html?catid=3&id=39) and [H sending cards](https://oss.novastar.tech/uploads/2025/06/H2-Video-Wall-Splicer-Specifications-V1.15.0.pdf).
- [MCTRL4K](https://oss.novastar.tech/uploads/2025/12/MCTRL4K-LED-Display-Controller-Specifications-V1.2.2.pdf), [MCTRL R5](https://www.novastar.tech/tpl/MCTRLR5.html), [MCTRL700](https://www.novastar.tech/tpl/MCTRL700.html), [MCTRL660 Pro](https://oss.novastar.tech/uploads/2025/12/MCTRL660-PRO-Independent-Controller-Specifications-V1.4.2.pdf), [MCTRL600](https://www.novastar.tech/tpl/MCTRL600.html) and [MCTRL300](https://www.novastar.tech/tpl/MCTRL300.html). For floor systems see the [MCTRL510 specification mirror](https://novastarled.com/PDF/Controllers/Controller-MCTRL510-Specifications-V1.0.0-.pdf) and [FTSC4000 rental specifications](https://a-loc.com/product/novastar-ftsc-4000-led-floor-scaler-controller-rental/1019).
- [TU comparison](https://www.novastar.tech/product/detail.html?catid=4&id=44), [TU40 Pro](https://oss.novastar.tech/uploads/2025/11/TU40-Pro-LED-Playback-Control-Processor-Specifications-V1.2.1.pdf), [TU4K Pro](https://oss.novastar.tech/uploads/2025/11/TU4K-Pro-LED-Playback-Control-Processor-Specifications-V1.2.0.pdf) and [Taurus comparison](https://www.novastar.tech/product/detail.html?catid=4&id=46).
- [CVT10 and CVT10 Pro](https://www.novastar.tech/accessories/accessories.html?catid=6), [CVT4K](https://oss.novastar.tech/uploads/2024/10/CVT4K-S-Fiber-Converter-Specifications-V1.0.6.pdf), [CVT310](https://oss.novastar.tech/uploads/2023/05/CVT310-Fiber-Converter-Specifications-V2.3.4.pdf), [CVT320](https://oss.novastar.tech/uploads/2023/05/CVT320-Fiber-Converter-Specifications-V2.3.3.pdf) and [CVT8-5G specification mirror](https://novastarled.com/PDF/Fiber%20Converters/CVT8-5G%20Fiber%20Converter%20Specifications-V1.0.4.pdf).
