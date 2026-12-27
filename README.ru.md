<p align="right"><a href="README.md">English</a> | <b>Русский</b></p>

# GoldNav

Навигация без waypoint-ов для Counter-Strike 1.6 / GoldSource. Нативный модуль Metamod +
AMXX-натусы: любая entity (кроме игроков) идёт в указанные координаты осмысленно — обходит
стены и ящики, поднимается по лестницам и пандусам, спрыгивает с уступов, огибает стоящих
на пути игроков.

Навигационная сетка строится сама при старте карты (доли секунды – пара секунд), никаких
файлов waypoint-ов готовить не нужно.

Версия: **1.3.0-dev** · Автор: **Hozon** · Telegram: [@AmxM0dX](https://t.me/AmxM0dX)

## Что нового в 1.3

- **Преследование.** `goldnav_follow_entity` ведёт NPC за движущейся целью. NPC останавливается на заданной дистанции и продолжает движение, когда цель удаляется.
- **Движение группы.** NPC учитывают встречное движение, уступают дорогу и ждут у занятой лестницы. В Pawn можно настроить дистанцию между NPC и приоритет прохода.
- **Окружение.** `goldnav_surround_entity` распределяет NPC вокруг цели и обновляет позиции при её перемещении. Если место недоступно, модуль ищет другой угол или увеличивает радиус.
- **Анимации.** Для восьми состояний можно назначить анимации по имени или номеру sequence и настроить скорость воспроизведения.
- **События и статистика.** Девять новых событий Pawn сообщают о начале движения, прыжке, приземлении, входе на лестницу и выходе с неё, застревании, перестроении пути, потере цели и препятствии. Команда `goldnav_stats` показывает нагрузку и статистику навигации.
- **Демонстрация.** На тестовом сервере включите `goldnav_scene.amxx`, зайдите за команду на `cs_assault` и выполните `gn_scene` в консоли сервера. Для досрочной остановки выполните `gn_scene_stop`.

Обновите модули Metamod и AMXX вместе с `goldnav.inc`. Все 10 автоматических тестов прошли на Windows и Linux. Пять сцен проверены на локальном HLDS под Windows.

[Windows](https://github.com/H0z0n/GoldNav/releases/tag/v1.3.0-dev-windows) · [Linux](https://github.com/H0z0n/GoldNav/releases/tag/v1.3.0-dev-linux) · [goldnav_scene.sma](pawn/examples/goldnav_scene.sma)

## Что нового в 1.2

- **Анимация бега.** Шестой аргумент `goldnav_move_to` задаёт индекс анимации модели.
  После остановки возвращается прежняя анимация. Старые вызовы продолжают работать.
- **Лестницы.** Entity поднимается и спускается по вертикальным `func_ladder` со свободным выходом.
- **Прыжки через ямы.** Задайте высоту и дальность. GoldNav проверит траекторию и сравнит
  прыжок с обходом. Дальность 0 отключает прыжки через ямы.
- **Плавность.** Сглажены повороты и переходы на лестнице. После приземления сохраняется инерция.

Обновите оба модуля и `goldnav.inc` вместе. [Пример для hostage.mdl](pawn/examples/goldnav_hostage.sma)
использует команды `gn_spawn`, `gn_go`, `gn_remove` и требует права ADMIN_RCON.
Подробнее в [описании API](docs/public_api.md).

## Что нового в 1.1

- **Динамические объекты.** Навмеш следит за картой: открылась или закрылась дверь, сломали стекло,
  кто-то поставил ящик или другую entity с `SOLID_BBOX` — участок сетки вокруг перестраивается сам,
  а идущие entity перепланируют путь. Отключается кваром `goldnav_dynamic 0`.
- **Прыжки.** `goldnav_set_jump_height(ent, высота)` — entity запрыгивает на уступы и ящики до
  заданной высоты; `goldnav_set_max_drop(ent, высота)` — с какой высоты готова спрыгивать.
- **Плавность.** Разгон и торможение с инерцией, повороты по дуге, поворот начинается заранее.

## Что внутри

| Файл | Куда класть | Что это |
|---|---|---|
| `goldnav_mm.dll` / `goldnav_mm.so` | `addons/metamod/dlls/` | сам модуль (Metamod-плагин) |
| `goldnav_amxx.dll` / `goldnav_amxx_i386.so` | `addons/amxmodx/modules/` | натусы для AMXX-плагинов |
| `goldnav.inc` | `addons/amxmodx/scripting/include/` | заголовок для `.sma` |
| `goldnav_chicken.amxx` | `addons/amxmodx/plugins/` | тестовый плагин с курицей |
| `goldnav_hostage.amxx` | `addons/amxmodx/plugins/` | пример с hostage.mdl |

Готовые файлы лежат в [`dist/`](dist/) (и приложены к релизу).

## Установка

1. Скопируйте файлы по таблице выше.
2. `addons/metamod/plugins.ini`:
   ```
   win32 addons\metamod\dlls\goldnav_mm.dll
   linux addons/metamod/dlls/goldnav_mm.so
   ```
3. `addons/amxmodx/configs/plugins.ini`: `goldnav_chicken.amxx` (нужен модуль fakemeta).
   Модуль `goldnav_amxx` в `modules.ini` прописывать не обязательно — подгрузится сам.
4. Запустите сервер. В консоли: `[GoldNav] navmesh [32x32] ready: N nodes ...`.

## Проверка: плагин с курицей

| Команда (консоль / чат) | Действие |
|---|---|
| `goldnav_chicken` / `/chicken` | заспавнить курицу (`models/chick.mdl`) там, куда смотрите |
| `goldnav_goto` / `/goto` | отправить своих кур в точку прицела (путь рисуется лучом) |
| `goldnav_goto x y z` | ...или в явные координаты |
| `goldnav_follow` / `/follow` | куры идут за вами |
| `goldnav_block` / `/block` | поставить по прицелу препятствие (красная курица) — куры пойдут в обход |
| `goldnav_unblock` / `/unblock` | убрать свои препятствия |
| `goldnav_stop`, `goldnav_remove`, `goldnav_where` | остановить / удалить / координаты прицела |

Квары плагина: `goldnav_chicken_speed 150`, `goldnav_chicken_jump 45`, `goldnav_chicken_path 1`,
`goldnav_chicken_admin 0`.

## Использование в своём плагине

```pawn
#include <goldnav>

public send(ent, Float:goal[3])
{
    goldnav_set_jump_height(ent, 45.0);  // необязательно: умеет запрыгивать на 45 юнитов
    goldnav_move_to(ent, goal, 200.0);   // дальше модуль всё делает сам
}

public goldnav_move_finished(ent, result)
{
    // result: GOLDNAV_STATE_ARRIVED или GOLDNAV_STATE_FAILED
}
```

Документация: [публичный API](docs/public_api.md) · [архитектура](docs/architecture.md) ·
[команды и квары сервера](docs/debug_commands.md) · [ограничения](docs/roadmap_deferred.md).

## Сборка

```
git submodule update --init --recursive
```
Windows: [docs/build_windows.md](docs/build_windows.md) · Linux: [docs/build_linux.md](docs/build_linux.md).
Ядро и юнит-тесты собираются без SDK: `-DGOLDNAV_BUILD_ENGINE_MODULE=OFF`.

## Что проверено

- 10 наборов юнит-тестов ядра (генератор, поиск пути, ходок, следование) на синтетическом мире.
- Живой HLDS под Windows (build 6153, Metamod 1.21-am, AMX Mod X 1.9, ReGameDLL): entity
  проходит маршруты «спавн ↔ спавн» на de_dust2, de_nuke, de_inferno, de_aztec, de_train,
  de_cbble, cs_office, cs_italy, cs_assault, cs_militia и останавливается в ~2 юнитах от цели.
- Linux-сборка (`.so`) собирается из тех же исходников и проходит те же юнит-тесты; на
  живом Linux-сервере эта версия ещё не запускалась.
- Версия 1.1 на живом сервере (de_dust2): обход поставленного на пути препятствия, прыжок на
  уступ 59 юнитов, 4 маршрута без перестроений пути. Двери на живом сервере не проверялись
  (механизм обновления сетки тот же, что для препятствий, и покрыт юнит-тестом).
- На cs_assault в Windows-клиенте проверены бег, подъём и спуск на 376 юнитов, прыжок и обход.

## Ограничения (кратко)

Модуль не двигает игроков и ботов. Entity сама не открывает двери (ждёт, пока откроют, или идёт в обход). Полный
список: [docs/roadmap_deferred.md](docs/roadmap_deferred.md).
