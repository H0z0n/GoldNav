# Серверные команды и квары GoldNav

Команды — только серверная консоль / rcon.

## Команды

- `goldnav_status` — состояние слоёв навмеша (узлы, очередь генерации), сколько entity ведётся,
  сколько динамических объектов отслеживается и сколько стоящих коробок учтено в сетке.
- `goldnav_rebuild` — перестроить навмеш заново (например, после смены `goldnav_cell_size`).
- `goldnav_findpath x1 y1 z1 x2 y2 z2 [hull=2]` — найти путь и напечатать точки.
  `hull`: 0 point, 1 ducking, 2 standing, 3 large.
- `goldnav_dump <файл> [layer=1]` — выгрузить узлы слоя в бинарный файл в папке игры
  (формат описан в `src/metamod/admin_commands.cpp`).

## Квары

- `goldnav_cell_size` (16) — шаг сетки, 8..32. Меньше — точнее в узких местах, но больше
  узлов. Применяется при `goldnav_rebuild` / смене карты.
- `goldnav_gen_budget_ms` (8) — сколько миллисекунд кадра можно тратить на генерацию.
- `goldnav_max_drop` (150) — с какой высоты entity ещё может спрыгнуть с уступа.
- `goldnav_max_jump` (64) — до какой высоты строить рёбра-прыжки (0 — не строить). Сама entity
  прыгает не выше, чем ей задано через `goldnav_set_jump_height`. Применяется при
  `goldnav_rebuild` / смене карты.
- `goldnav_dynamic` (1) — следить за дверями и поставленными на карту entity и перестраивать
  сетку вокруг них. 0 — навмеш статичный, как в 1.0.
- `goldnav_debug` (0) — 1: рисовать лучами сетку вокруг первого игрока (зелёный — шаг,
  красный — спрыгивание, синий — прыжок) и пути идущих entity (жёлтый); писать в консоль причины
  перестроения путей. Для отладки, не для боевого сервера.

Высота ступеньки и гравитация берутся из движковых `sv_stepsize` и `sv_gravity`.

## Performance controls / Производительность (1.7)

- `goldnav_route_cache 128` limits the number of complete walking paths (0 disables, maximum 1024). Exact endpoints, hull, bounds, flags, crouch, ladder set and movement limits must match. Entries live five seconds and contain at most 128 points. Dirty volumes evict intersecting routes. Changes to risk zones clear all entries. Hits still probe each segment. Jumps and ladder actions are excluded.
- `goldnav_disk_cache 1` stores a versioned layer in `addons/goldnav/cache/<map>.goldnav.<layer>.gnc` under the game directory. The module checks BSP CRC32, initial geometry, generation settings, record bounds and payload CRC. `goldnav_cache_info` prints statistics, `goldnav_cache_clear` removes only this map’s generated layers and `goldnav_rebuild` skips reading and regenerates them. CRC detects accidental damage. Protect the cache directory from unauthorized writers.
- `goldnav_path_budget_ms 2` limits planning per frame. The scheduler checks time between jobs. A single search may exceed the limit. Zero disables budgeting. Synchronous Pawn path queries bypass this queue. `goldnav_status` prints deferred count, queue peak, wait time, throughput and CPU wall time. `goldnav_findpath x1 y1 z1 x2 y2 z2 hull repetitions` runs up to 100 queries.
- `gn_stress 100` or `gn_stress 200` requires goldnav_stress.amxx, FakeMeta and a fresh isolated de_dust2 instance per run. Never run it on a live game.

Кэш маршрутов настраивается через goldnav_route_cache от 0 до 1024. Срок 5 секунд, до 128 точек без специальных переходов. Параметры и позиции должны совпадать. Перед повторным использованием модуль проверяет проходы. При изменении препятствия сбрасываются пересекающие его маршруты, при изменении зон — все.

Дисковый кэш включается через goldnav_disk_cache. Проверяются контрольные суммы карты и данных, параметры генерации, геометрия и границы записей. goldnav_cache_info показывает статистику, goldnav_cache_clear удаляет файлы построенных слоёв только текущей карты, goldnav_rebuild перестраивает их. При недоступном диске модуль продолжает работать в памяти.

Бюджет goldnav_path_budget_ms проверяется между расчётами. Один поиск может превысить бюджет. Ноль снимает ограничение. Синхронные запросы Pawn выполняются сразу. goldnav_status показывает загрузку очереди, ожидание и время расчётов. Для нагрузочного теста запускайте gn_stress только на свежей изолированной de_dust2 с FakeMeta.
