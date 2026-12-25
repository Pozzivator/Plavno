# Сборка и выпуск обновлений

Памятка для разработки и релизов **Plavno**.

## Сборка из исходников (Windows)

Нужен **Python 3.8+** (компилятор `ziglang==0.13.0` ставится автоматически):

```powershell
python build_win.py
```

Готовый файл появится рядом как `Plavno.exe` (при пересборке старая версия сохраняется в `Plavno-before-update.exe`).

## Как выпускать обновления

В репозитории настроен GitHub Actions workflow (`.github/workflows/release.yml`).

1. Обновите `CHANGELOG.md`.
2. Обновите `PLAVNO_VERSION` и `PLAVNO_VERSION_W` в `src/updater.h`.
3. Закоммитьте изменения и отправьте тег версии:

```powershell
git add .
git commit -m "Release v2.7.0"
git tag v2.7.0
git push origin main
git push origin v2.7.0
```

GitHub автоматически соберёт `Plavno.exe`, упакует `Plavno-windows-x64.zip`, посчитает `SHA256SUMS.txt` и опубликует готовый **Release**.
