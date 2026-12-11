#!/usr/bin/env python3
"""Aplica a camada do FC 27 Amaral numa CÓPIA do Peanuts Native (nunca no submódulo).

Cada edição procura um trecho exato e falha com mensagem clara se ele não aparecer o número esperado de vezes: quando uma versão nova do
Peanuts mudar um desses pontos, o build para aqui em vez de gerar um APK diferente do esperado.

Edições (todas no app Android do Peanuts):
  1. applicationId e nome do app vêm de -Pfc27AppId e -Pfc27Label (o identificador fixo do FC 27 Amaral);
  2. as fontes Java próprias (android/java), os recursos (android/res) e os assets gerados (fc27-assets) entram no sourceSet main;
  3. a biblioteca nativa própria (native/fc27core → libfc27core.so) entra no CMake do app e na lista de alvos;
  4. a tela de entrada passa a ser a nossa (io.github.rickamaral94.fc27.Fc27Activity); a do Peanuts continua no APK, sem o ícone de launcher,
     aberta pelo botão "Configurações do runtime".

Uso: overlay_peanuts.py <cópia do peanuts-native> <raiz do fc27port_android> <pasta de assets gerados>
"""
import os
import sys
from pathlib import Path


def edit(path: Path, old: str, new: str, count: int = 1):
    text = path.read_text(encoding='utf-8')
    n = text.count(old)
    if n != count:
        sys.exit(f'[overlay] {path}: esperava {count} ocorrência(s) de:\n{old}\n… e achei {n}. O Peanuts mudou neste ponto: revise tools/overlay_peanuts.py')
    text = text.replace(old, new)
    tmp = path.with_suffix(path.suffix + '.fc27tmp')
    tmp.write_text(text, encoding='utf-8')
    os.replace(tmp, path)   # arquivo novo: uma cópia por hardlink nunca altera o original


def main():
    pn, fc, assets = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve()
    app = pn / 'android' / 'app'
    gradle = app / 'build.gradle'
    edit(gradle,
         "applicationId nxApp ? \"dev.nxnative.android.$nxAppId\" : 'dev.nxnative.android'",
         "applicationId providers.gradleProperty('fc27AppId').getOrElse(nxApp ? \"dev.nxnative.android.$nxAppId\" : 'dev.nxnative.android')   // FC27")
    edit(gradle,
         "resValue 'string', 'app_name', nxApp ? nxLabel : 'Peanuts Native test'",
         "resValue 'string', 'app_name', providers.gradleProperty('fc27Label').getOrElse(nxApp ? nxLabel : 'Peanuts Native test')   // FC27")
    edit(gradle,
         "            java.srcDirs += 'src/ondevice/java'\n",
         "            java.srcDirs += 'src/ondevice/java'\n"
         f"            java.srcDirs += '{fc / 'android' / 'java'}'   // FC27: o app próprio\n"
         f"            res.srcDirs += '{fc / 'android' / 'res'}'   // FC27\n"
         f"            assets.srcDirs += '{assets}'   // FC27: executável do autoteste e dados do build\n")
    edit(gradle, "+ (nxApp == 'peanuts' ? ['nximport'] : [])))", "+ (nxApp == 'peanuts' ? ['nximport'] : []) + ['fc27core']))", count=2)
    edit(app / 'src' / 'main' / 'cpp' / 'CMakeLists.txt',
         "add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../../../../dm/peanuts/import ${CMAKE_CURRENT_BINARY_DIR}/nximport)",
         "add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../../../../dm/peanuts/import ${CMAKE_CURRENT_BINARY_DIR}/nximport)\n"
         f"add_subdirectory({fc / 'native' / 'fc27core'} ${{CMAKE_CURRENT_BINARY_DIR}}/fc27core)   # FC27: libfc27core.so")
    manifest = app / 'src' / 'main' / 'AndroidManifest.xml'
    edit(manifest,
         """            android:name=".MainActivity"
            android:theme="@style/Theme.Banana"
            android:launchMode="singleTask"
            android:exported="true"
            android:configChanges="orientation|screenSize|screenLayout|keyboardHidden">
            <intent-filter>
                <action android:name="android.intent.action.MAIN" />
                <category android:name="android.intent.category.LAUNCHER" />
            </intent-filter>
        </activity>""",
         """            android:name=".MainActivity"
            android:theme="@style/Theme.Banana"
            android:launchMode="singleTask"
            android:exported="false"
            android:configChanges="orientation|screenSize|screenLayout|keyboardHidden" />
        <!-- FC27: a tela de entrada do FC 27 Amaral -->
        <activity
            android:name="io.github.rickamaral94.fc27.Fc27Activity"
            android:label="@string/app_name"
            android:theme="@android:style/Theme.DeviceDefault.NoActionBar"
            android:launchMode="singleTask"
            android:exported="true"
            android:configChanges="orientation|screenSize|screenLayout|smallestScreenSize|keyboard|keyboardHidden|navigation">
            <intent-filter>
                <action android:name="android.intent.action.MAIN" />
                <category android:name="android.intent.category.LAUNCHER" />
            </intent-filter>
        </activity>""")
    print('[overlay] camada do FC 27 Amaral aplicada em', pn)


if __name__ == '__main__':
    main()
