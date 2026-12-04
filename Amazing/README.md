# AetherKill — Amazing Online

Версия плагина эффектов убийства для Amazing Online. Исходники и необходимые библиотеки находятся в этом репозитории.

## Сборка

Нужны Visual Studio 2022 с компонентом «Разработка классических приложений на C++», Windows SDK и [Plugin-SDK](https://github.com/DK22Pac/plugin-sdk).

Укажите путь к Plugin-SDK в `PLUGIN_SDK_DIR`, затем запустите:

```bat
set PLUGIN_SDK_DIR=D:\CODING\PLUGIN-SDK
build.cmd
```

Собранный `AetherKillAmazing.dll` появится в `bin\Amazing\Release\`.
