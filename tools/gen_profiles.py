#!/usr/bin/env python3
"""Gera native/fc27core/gen/fc27_profiles.h a partir do perfil do FC 27 no Peanuts Native (submódulo).

Lê dm/games/0100C49025D3E000/game.tsv: as linhas `build` (versão do CNMT, versão de exibição, build IDs de main e sdk) e
`fps_lock` (o regulador de quadros que o Peanuts sabe levar a 60 fps na velocidade certa). O status curto de cada build vem
do README do perfil (seção Status / Android bring-up), resumido aqui à mão com a data da leitura.

Uso: gen_profiles.py <raiz do peanuts-native> <saída .h>
"""
import subprocess
import sys
from pathlib import Path

TITLE = '0100C49025D3E000'

# O que o Peanuts Native 0.2.0 publicou de cada build (dm/games/0100C49025D3E000/README.md, lido em 2026-12-11).
# Resultados de outro hardware (AYN Thor) e do Mac: não são medições deste projeto no Odin.
STATUS = {
    '1.8d.310c': 'Peanuts: partida clássica a 60 fps no Mac (2026-10-29); sem linha build no perfil',
    '1.8d.6523': 'Peanuts: partida clássica a 59,7-59,9 fps no AYN Thor, Turnip R5',
    '1.8d.f570': 'Peanuts: regulador portado por desmontagem; não rodado em telefone',
    '1.8f.2caf': 'Peanuts: primeiro tempo inteiro no AYN Thor, Turnip 27.0.0-R2, mediana 58,5 fps; driver do sistema trava ao carregar a partida',
}


def main():
    root, out = Path(sys.argv[1]), Path(sys.argv[2])
    tsv = root / 'dm' / 'games' / TITLE / 'game.tsv'
    builds, locks = [], set()
    for line in tsv.read_text(encoding='utf-8').splitlines():
        if not line or line.startswith('#'):
            continue
        c = line.split('\t')
        if c[0] == 'build':
            ver = int(c[1].lstrip('v'))
            mods = dict(x.split('=', 1) for x in c[3:] if '=' in x)
            builds.append((ver, c[2], mods.get('main', ''), mods.get('sdk', '')))
        elif c[0] == 'fps_lock':
            locks.add(c[1])
    # 1.8d.310c não tem linha build (o perfil a cita só no fps_lock e no README): entra pela linha fps_lock, versão 393216 do README
    known_mains = {b[2] for b in builds}
    if 'a48c0de3bc353efa0e4d359bde05ef24' in locks and 'a48c0de3bc353efa0e4d359bde05ef24' not in known_mains:
        sdk = builds[0][3] if builds else ''
        builds.insert(0, (393216, '1.8d.310c', 'a48c0de3bc353efa0e4d359bde05ef24', sdk))
    try:
        commit = subprocess.run(['git', '-C', str(root), 'rev-parse', 'HEAD'], capture_output=True, text=True, check=True).stdout.strip()
    except Exception:
        commit = 'desconhecido'
    rows = []
    for ver, disp, main_b, sdk_b in sorted(builds):
        for v in (main_b, sdk_b):
            if len(v) != 32 or any(ch not in '0123456789abcdef' for ch in v):
                sys.exit(f'build ID inválido no perfil: {v!r}')
        st = STATUS.get(disp, 'Peanuts: sem relato publicado')
        rows.append(f'    {{ {ver}u, "{disp}", "{main_b}", "{sdk_b}", {1 if main_b in locks else 0}, "{st}" }},')
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text('// Gerado por tools/gen_profiles.py a partir do perfil do Peanuts Native. Não edite à mão.\n'
                   f'#define FC27_PROFILE_SOURCE "igawa6/peanuts-native@{commit}"\n'
                   'static const Fc27Build k_builds[] = {\n' + '\n'.join(rows) + '\n};\n', encoding='utf-8')


if __name__ == '__main__':
    main()
