#!/usr/bin/env python3
"""Turn the vendor LCM init (jd936x_wxga_dsi_vdo_onyx.c, FITI "TAH TG BOE")
into an init function for panel-jadard-jd9365da-h3.c.
Usage: gen-panel.py <vendor .c> > init.inc"""
import re, sys
src = open(sys.argv[1]).read()
body = src[src.index('static void init_onyx_fiti_tah_tg_boe_lcm(void)'):]
body = body[:body.index('\n}\n')]
tok = re.compile(r'data_array\[(\d+)\]\s*=\s*(0x[0-9A-Fa-f]+);|dsi_set_cmdq\(data_array,\s*(\d+),\s*1\);|MDELAY\((\d+)\);|/\*\s*(.*?)\s*\*/')
out, pend, n = [], None, 0
for m in tok.finditer(body):
    idx, val, cnt, ms, com = m.groups()
    if val:
        assert idx == '0' and pend is None, m.group()
        pend = int(val, 16)
    elif cnt:
        assert cnt == '1' and pend is not None
        # DCS short write with one parameter: 0xPPCC1500
        assert pend & 0xffff == 0x1500, hex(pend)
        cmd, par = pend >> 16 & 0xff, pend >> 24
        out.append(f'\tjd9365da_switch_page(&dsi_ctx, 0x{par:02x});' if cmd == 0xe0 else
                   f'\tmipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x{cmd:02x}, 0x{par:02x});')
        pend = None; n += 1
    elif ms:
        out.append(f'\tmipi_dsi_msleep(&dsi_ctx, {ms});')
assert pend is None and n == body.count('dsi_set_cmdq(')
print('static int onyx_tah_tg_boe_init_cmds(struct jadard *jadard)\n{\n\tstruct mipi_dsi_multi_context dsi_ctx = { .dsi = jadard->dsi };\n')
print('\n'.join(out))
print('\n\treturn dsi_ctx.accum_err;\n}')
print(f'{n} commands', file=sys.stderr)
