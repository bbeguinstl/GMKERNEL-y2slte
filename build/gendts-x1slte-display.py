#!/usr/bin/env python3
# Build exynos990-x1slte-display.dtsi from the stock 4.19 DT (vendor DPU bindings).
import re, sys
S = '/root/mainline-7/android_kernel_samsung_exynos990'
D = S + '/arch/arm64/boot/dts'
OUT = '/root/mainline-7/GMKERNEL/arch/arm64/boot/dts/exynos/exynos990-x1slte-display.dtsi'

def block(text, start_re):
    m = re.search(start_re, text, re.M)
    assert m, start_re
    i = text.rfind('\n', 0, m.start()) + 1
    depth = 0; j = text.index('{', m.start())
    while True:
        c = text[j]
        if c == '{': depth += 1
        elif c == '}':
            depth -= 1
            if depth == 0:
                end = text.index(';', j) + 1
                return text[i:end]
        j += 1

def dedent(b):
    lines = b.split('\n')
    ind = min(len(l) - len(l.lstrip('\t')) for l in lines if l.strip())
    return '\n'.join('\t' + l[ind:] if l.strip() else '' for l in lines)

irq = {}
for l in open(S + '/include/dt-bindings/interrupt-controller/exynos9830.h'):
    m = re.match(r'#define (INTREQ__\w+)\s+(\d+)', l)
    if m: irq[m.group(1)] = m.group(2)

def fix(b):
    b = re.sub(r'INTREQ__\w+', lambda m: irq[m.group(0)], b)
    b = b.replace('gpios = <&gpc0 4 0xf>;', 'gpios = <&gpc0 4 0>;	/* TE; the 4.19 cell held the EINT function */')
    b = b.replace('<&clock GATE_DPU_DPU>', '<&cmu_top CLK_DOUT_CMU_DPU>')
    b = re.sub(r'\n\s*iommus = <&sysmmu_dpu0>, <&sysmmu_dpu1>, <&sysmmu_dpu2>;', '', b)
    b = re.sub(r'@0x([0-9A-Fa-f]+)', lambda m: '@' + m.group(1).lower(), b)
    return b

dpu = open(D + '/exynos/exynos9830-dpu.dtsi').read()
lcd = open(D + '/exynos/exynos9830-display-lcd.dtsi').read()
frq = open(D + '/exynos/exynos9830-mipi-dsi-freq.dtsi').read()
mod = open(D + '/samsung/exynos990-hubble_panel_display_modes.dtsi').read()
brd = open(D + '/samsung/exynos990-x1s_common.dtsi').read()

nodes = []
for lab in ['dpp_0', 'dpp_1', 'dpp_2', 'dpp_3', 'dpp_4', 'dpp_5', 'dpp_6', 'disp_ss',
            'mipi_phy_dsim0_m4m4', 'dsim_0', 'panel_0', 'panel_drv_0',
            'decon_f', 'decon_s', 'decon_t']:
    nodes.append(dedent(fix(block(dpu, r'^\s*%s: ' % lab))))
for lab in ['freq_1143', 'freq_1150', 'freq_1157', 'freq_1176']:
    nodes.append(dedent(block(frq, r'^\s*%s: ' % lab)))
nodes.append(dedent(block(lcd, r'^\s*s6e3hab: ')))
m = re.search(r'^\s*hubble_panel_display_modes:\s*\n', mod, re.M)
modes = block(mod[m.end():], r'^\s*hubble_panel_display_modes \{')
nodes.append(dedent('hubble_panel_display_modes:\n' + modes))

# board part of panel_drv_0 (gpios, regulators, panel-lookup) from x1s_common
pd = block(brd, r'^&panel_drv_0 \{')
pd = re.sub(r'\n\s*pinctrl-names = "default";\n\s*pinctrl-0 = <[^>]*>;', '', pd)
pd = pd.replace('<&dp_ldo4>', '<&panel_vci>').replace('<&dp_ldo1>', '<&panel_vdd3>') \
       .replace('<&dp_buck>', '<&panel_vddr>').replace('<&dp_elvss>', '<&panel_elvss>')
pd = re.sub(r'\n\t\t\tirq-pend \{[^}]*\};', '', pd)

out = ['''// SPDX-License-Identifier: GPL-2.0
/*
 * Exynos 990 DPU (DECON/DPP/DSIM) + S6E3HAB for the legacy fbdev driver.
 * Generated from the stock 4.19 DT by gendts.py; vendor bindings, not upstream ones.
 */

#include <dt-bindings/display/exynos-display.h>
#include <dt-bindings/display/panel-display.h>
#include <dt-bindings/clock/samsung,exynos990.h>

/ {
	aliases {
		panel0 = &panel_0;
		panel_drv0 = &panel_drv_0;
		dpp0 = &dpp_0;
		dpp1 = &dpp_1;
		dpp2 = &dpp_2;
		dpp3 = &dpp_3;
		dpp4 = &dpp_4;
		dpp5 = &dpp_5;
		dpp6 = &dpp_6;
		dsim0 = &dsim_0;
		decon0 = &decon_f;
		decon1 = &decon_s;
		decon2 = &decon_t;
	};

	/*
	 * shortcut: fixed stand-ins for the S2DOS05 panel rails, which S-Boot
	 * leaves on; panel off/LPM cannot cut power until the S2DOS05 is described.
	 */
	panel_vci: regulator-panel-vci {
		compatible = "regulator-fixed";
		regulator-name = "ddi-vci";
		regulator-min-microvolt = <3000000>;
		regulator-max-microvolt = <3000000>;
		regulator-always-on;
	};

	panel_vdd3: regulator-panel-vdd3 {
		compatible = "regulator-fixed";
		regulator-name = "ddi-vdd3";
		regulator-min-microvolt = <1800000>;
		regulator-max-microvolt = <1800000>;
		regulator-always-on;
	};

	panel_vddr: regulator-panel-vddr {
		compatible = "regulator-fixed";
		regulator-name = "ddr-vddr";
		regulator-min-microvolt = <1800000>;
		regulator-max-microvolt = <1800000>;
		regulator-always-on;
	};

	panel_elvss: regulator-panel-elvss {
		compatible = "regulator-fixed";
		regulator-name = "elvss";
		regulator-always-on;
	};

	/* DPU SysMMUs (stock exynos9830-sysmmu.dtsi), on the mainline exynos-iommu */
	sysmmu_dpu0: iommu@19100000 {
		compatible = "samsung,exynos-sysmmu";
		reg = <0x0 0x19100000 0x9000>;
		interrupts = <GIC_SPI %s IRQ_TYPE_LEVEL_HIGH>;
		clocks = <&oscclk>;	/* gate left on by S-Boot; no CMU_DPU driver */
		clock-names = "sysmmu";
		#iommu-cells = <0>;
	};

	sysmmu_dpu1: iommu@19110000 {
		compatible = "samsung,exynos-sysmmu";
		reg = <0x0 0x19110000 0x9000>;
		interrupts = <GIC_SPI %s IRQ_TYPE_LEVEL_HIGH>;
		clocks = <&oscclk>;
		clock-names = "sysmmu";
		#iommu-cells = <0>;
	};

	sysmmu_dpu2: iommu@19120000 {
		compatible = "samsung,exynos-sysmmu";
		reg = <0x0 0x19120000 0x9000>;
		interrupts = <GIC_SPI %s IRQ_TYPE_LEVEL_HIGH>;
		clocks = <&oscclk>;
		clock-names = "sysmmu";
		#iommu-cells = <0>;
	};
''' % (irq['INTREQ__SYSMMU_DPUD0_S1_NS'], irq['INTREQ__SYSMMU_DPUD1_S1_NS'], irq['INTREQ__SYSMMU_DPUD2_S1_NS'])]
nodes = [n.replace('lcd_info = <&s6e3hab>, <&s6e3ha8>, <&s6e3ha9>;', 'lcd_info = <&s6e3hab>;') for n in nodes]
out += ['\n'.join(n.split('\n')) + '\n' for n in nodes]
out.append('};\n')
out.append('''
/*
 * The DSIM is the DPU's DMA master (the DECON maps DSI buffers on it), so it
 * owns the SysMMUs and the S-Boot splash, mapped 1:1 so scanout survives the
 * IOMMU taking over.
 */
&dsim_0 {
	iommus = <&sysmmu_dpu0>, <&sysmmu_dpu1>, <&sysmmu_dpu2>;
	memory-region = <&cont_splash_mem>;
};

&cont_splash_mem {
	compatible = "exynos,fb_handover";
	iommu-addresses = <&dsim_0 0x0 0xf1000000 0x1194000>;
};

&s6e3hab {
	size = <64 144>;
};
''')
out.append(pd.replace('&panel_drv_0 {\n    status = "okay";', '&panel_drv_0 {\n\tstatus = "okay";') + '\n')
open(OUT, 'w').write('\n'.join(out))
print('wrote', OUT)
