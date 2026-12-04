# AetherKill — ERP / SA-MP

Плагин эффектов убийства для GTA San Andreas и SA-MP. Исходники и зависимости находятся в этом репозитории.

## Сборка

Нужны Visual Studio 2022 с компонентом «Разработка классических приложений на C++», Windows SDK и [Plugin-SDK](https://github.com/DK22Pac/plugin-sdk).

Укажите путь к Plugin-SDK в `PLUGIN_SDK_DIR` или передайте его MSBuild:

```bat
set PLUGIN_SDK_DIR=D:\CODING\PLUGIN-SDK
build.cmd
```

Собранный `AetherKill.asi` появится в `bin\GTA-SA\Release\`. Чтобы собрать Debug, выполните `build.cmd Debug`.
