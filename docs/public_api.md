# Публичный API GoldNav

## AMXX (`#include <goldnav>`)

Заголовок — `pawn/include/goldnav.inc`, пример — `pawn/examples/goldnav_chicken.sma`.

```pawn
native bool:goldnav_move_to(entity, const Float:goal[3], Float:speed = 200.0, hull = GOLDNAV_HULL_AUTO, flags = 0, run_sequence = -1);
native goldnav_stop_following(entity);
native goldnav_get_state(entity);                       // GOLDNAV_STATE_*
native goldnav_set_jump_height(entity, Float:height);   // как высоко запрыгивает (0 — не прыгает)
native goldnav_set_jump_length(entity, Float:length);  // дальность через проём, 0..512
native goldnav_set_max_drop(entity, Float:height);      // с какой высоты спрыгивает (< 0 — общий предел)
native bool:goldnav_is_ready(hull = GOLDNAV_HULL_STANDING);

native bool:goldnav_find_path(const Float:from[3], const Float:to[3], Float:outPath[], maxLen, &outLen, hull = GOLDNAV_HULL_STANDING);
native bool:goldnav_find_path_to_entity(entity, const Float:from[3], Float:outPath[], maxLen, &outLen, hull = GOLDNAV_HULL_STANDING);
native goldnav_move_along_path(entity, const Float:path[], pathLen, Float:speed);

forward goldnav_move_finished(entity, result);          // ARRIVED или FAILED
```

`goldnav_move_to` — основной натив: находит путь, ведёт entity каждый кадр, перестраивает
путь при сбоях и останавливает её в цели. Если навмеш ещё строится, запрос ждёт сам
(состояние `PENDING`). Цель не обязана быть достижимой: entity подойдёт как можно ближе
(с флагом `GOLDNAV_MOVE_EXACT` — вернёт `FAILED`).

**Прыжки и спрыгивание.** По умолчанию entity берёт только ступеньки (`sv_stepsize`, 18) и
спрыгивает с уступов до `goldnav_max_drop` (150). `goldnav_set_jump_height` разрешает ей
запрыгивать на уступы и ящики до заданной высоты (прыжок игрока CS — 45, с приседом — 63;
рёбра-прыжки строятся до `goldnav_max_jump`, 64). Значения запоминаются за entity до её удаления
и действуют со следующего `goldnav_move_to`. `goldnav_find_path` прыжки не использует — он
ищет путь "пешком".

**Динамические объекты.** Двери, платформы, ломаемые стёкла и стоящие entity с `SOLID_BBOX`
учитываются автоматически: объект сменил положение и остановился (дверь — 0.3 с, коробка — 1 с) —
сетка вокруг перестраивается, идущие entity перепланируют путь. Игроки, монстры (`FL_MONSTER`)
и entity, которых GoldNav сейчас ведёт, препятствиями в сетке не считаются — их обходит на месте
сам "ходок". Entity, которую GoldNav довёл и оставил стоять, через секунду становится
препятствием для остальных.

**Состояния:** `IDLE` 0, `PENDING` 1, `MOVING` 2, `ARRIVED` 3, `FAILED` 4.

**Флаги:** `GOLDNAV_MOVE_NO_TURN` (не поворачивать entity), `NO_DROP` (не спрыгивать с
уступов), `NO_TOUCH` (не вызывать Touch у задетых entity), `EXACT`.

**Пути** (`outPath`/`path`) — плоские массивы `x0,y0,z0, x1,y1,z1, ...` длиной `maxLen*3`;
точки — положение «ног» (пол), стартовая не включается; максимум 256 точек.

### Хуллы и размер entity

Движок сталкивает entity с картой одним из четырёх размеров, выбирая по её bbox:

| ширина bbox | высота | хулл | константа |
|---|---|---|---|
| ≤ 8 | любая | точка в origin | `GOLDNAV_HULL_POINT` |
| ≤ 36 | ≤ 36 | 32x32x36 | `GOLDNAV_HULL_DUCKING` |
| ≤ 36 | > 36 | 32x32x72 | `GOLDNAV_HULL_STANDING` |
| > 36 | любая | 64x64x64 | `GOLDNAV_HULL_LARGE` |

Задавайте bbox ровно одного из этих размеров (например, `{-16,-16,0}` – `{16,16,36}`),
иначе движок подставит ближайший хулл со смещением относительно origin (GoldNav это
смещение учитывает, но визуально entity будет идти не по центру пути). `HULL_AUTO` берёт
хулл по bbox entity. Слои point и large строятся при первом обращении.

### Требования к entity

- Любая entity, кроме игроков/ботов.
- Рекомендуемый movetype — `MOVETYPE_PUSHSTEP` (клиент плавно интерполирует движение).
- Пока GoldNav ведёт entity, он сам меняет её `origin`, держит `velocity` нулевой и
  `FL_ONGROUND` взведённым; поворачивает `angles[1]` по ходу движения.
- При `run_sequence = -1` анимацией управляет плагин. Для бега передайте индекс
  последовательности своей модели. При остановке, прыжке и на лестнице GoldNav
  возвращает прежнюю анимацию. У `models/hostage.mdl` бег имеет индекс 2.

### Пример движения через проём

```pawn
goldnav_set_jump_height(ent, 45.0)
goldnav_set_jump_length(ent, 128.0)
goldnav_move_to(ent, goal, 200.0, GOLDNAV_HULL_AUTO, GOLDNAV_MOVE_NO_DROP, 2)
```

Дальность измеряется в юнитах по горизонтали между точками отрыва и приземления.
Она зависит от сетки и размеров hull. На обеих сторонах нужна опора, перепад
допускается в пределах ступеньки. Планировщик проверяет дугу по восьми направлениям
и сравнивает стоимость прыжка с обходом. Для запрета спрыгивания на дно ставьте
`GOLDNAV_MOVE_NO_DROP`. Нулевая дальность сохраняет прыжки на уступы.

Вертикальные `func_ladder` с доступными входом и выходом используются автоматически
в обе стороны. Во время перехода новая цель применяется после выхода на опору.
Специальные переходы планирует `goldnav_move_to`. Список координат из
`goldnav_find_path` не содержит команд для прыжка или лестницы.

## C API (для Metamod-плагинов)

`include/goldnav/goldnav_api.h` — те же функции в виде `extern "C"`:
`GoldNav_MoveEntityTo`, `GoldNav_StopFollowing`, `GoldNav_GetEntityState`,
`GoldNav_SetEntityJumpHeight`, `GoldNav_SetEntityMaxDrop`,
`GoldNav_FindPath`, `GoldNav_FindPathToEntity`, `GoldNav_MoveEntityAlongPath`,
`GoldNav_IsNavMeshReady`, `GoldNav_IsHullReady`, `GoldNav_SetMoveCallback`,
`GoldNav_GetVersion`, `GoldNav_EdictByIndex`. Только сырые указатели и длины — никаких
STL-типов через границу DLL.

## Как goldnav_amxx находит goldnav_mm

`goldnav_amxx` не линкуется на `goldnav_mm`: при первом вызове натива он находит уже
загруженный Metamod-ом модуль (`GetModuleHandle` / `dlopen(RTLD_NOLOAD)`) и берёт функции
по именам. Поэтому файлы можно класть в стандартные папки, порядок загрузки не важен.
Если `goldnav_mm` не загружен или версии не совпадают: `goldnav_is_ready()` вернёт 0,
остальные натусы запишут ошибку в лог AMXX. Обновляйте оба файла вместе.


### Как поставить модель на землю

Для стандартной `models/hostage.mdl` начало координат находится у ступней. После
SetModel задайте размер и поместите origin на уровне пола с небольшим зазором.

```pawn
engfunc(EngFunc_SetSize, ent, Float:{-16.0,-16.0,0.0}, Float:{16.0,16.0,72.0})
set_pev(ent, pev_movetype, MOVETYPE_PUSHSTEP)
```

У модели с началом координат в центре границы по Z могут быть другими.
GoldNav использует фактический bbox entity для привязки к поверхности.

Пример `pawn/examples/goldnav_hostage.sma` требует fakemeta и права ADMIN_RCON.
Наведитесь на свободный пол, выполните `gn_spawn`, затем укажите цель прицелом и
выполните `gn_go`. Команда `gn_remove` удаляет тестовую entity. Серверная
переменная `gn_jump_length` задаёт дальность для следующего маршрута.

### Risk zones / Зоны риска (1.4)
Pawn `goldnav_set_risk(id, center, radius, penalty, blocked = false, lifetime = 0.0)` returns a positive handle or 0 on error. Pass 0 to create or a live handle to replace. `goldnav_remove_risk(id)` returns success. C++ `GoldNav_SetRisk` takes the same arguments and removes on a null center. Up to 128 spheres per map. Center and radius use world units at foot level. Penalties (0–1000000) add per intersecting graph edge. Blocked spheres reject entry, including a start or goal inside. Lifetime is in seconds (0 until map change or removal, maximum 86400). Changes request replanning. Actual movement checks each swept foot segment.

Передайте 0 для создания сферы или её номер для изменения. Результат 0 означает ошибку. Удаление через `goldnav_remove_risk`, в C++ через нулевой указатель центра. На карте до 128 сфер. Радиус и центр задаются в игровых единицах на уровне ног. Штрафы от 0 до 1000000 суммируются за каждое пересечённое ребро. Запрет исключает также старт и цель внутри сферы. Срок до 86400 секунд, 0 до удаления или смены карты. Изменения вызывают перепланирование. Модуль проверяет отрезок движения ног на каждом шаге.

### Dynamic brushes / Динамические объекты
With dynamic tracking enabled, solid BSP brushes (func_door, func_door_rotating, func_plat, func_train, func_breakable, func_wall_toggle) are sampled every 250 ms. Changes to bounds or orientation settle for 300 ms before local regeneration. A blocked agent can wait and retry for 3 seconds. Platforms are usable at rest. Calling elevators and scripted rides between stops are unsupported.

При включённом динамическом отслеживании модуль проверяет указанные SOLID_BSP каждые 250 мс. После стабилизации границ и углов в течение 300 мс перестраивается затронутая область. При блокировке агент может ждать прохода до 3 секунд. Платформы доступны на остановках. Вызов лифта и управление поездкой не реализованы.

### Auto crouch / Автоприседание
Enable with `goldnav_set_auto_crouch(entity, true)` or `GoldNav_SetAutoCrouch` before AUTO navigation. Supports centered 32×32×72 BBOX/SLIDEBOX NPCs only. The planner uses the 36-unit duck hull. Movement traces both postures, keeps the feet fixed and selects the CROUCH animation when configured. Active request event `goldnav_crouch_changed(entity, bool:crouched)`. Cancellation beneath a ceiling defers standing until clearance returns.

Включите до движения с AUTO. Поддерживаются NPC с центрированным по горизонтали корпусом 32×32×72. Планирование использует высоту 36. Модуль проверяет оба корпуса, сохраняет положение ног и использует настроенную анимацию CROUCH. Событие относится к действующему запросу. При отмене в тоннеле NPC встанет, когда над ним освободится место.

### Acceleration / Ускорение
`goldnav_set_acceleration(entity, 300.0, 500.0)` or `GoldNav_SetAcceleration` sets ground acceleration and braking in units/s² (1–100000 each). Two zeros restore legacy movement. Collision, exact arrival, jumps and ladders take precedence over these limits.

Первый предел задаёт разгон, второй торможение в игровых единицах/с². Два нуля возвращают прежний алгоритм. Столкновения, точная остановка, прыжки и лестницы имеют приоритет.

### Patrol / Патруль (1.5)
`goldnav_patrol(entity, xyz, waits, count, speed, mode, flags)` copies 1–128 triples of foot coordinates from a flat array and one wait in seconds per point. Use GOLDNAV_PATROL_ONCE, GOLDNAV_PATROL_LOOP or GOLDNAV_PATROL_PINGPONG. `goldnav_patrol_point(entity, point)` reports a zero-based index. Pause or resume with `goldnav_patrol_pause(entity, true/false)`. Stop with `goldnav_stop_following`. C++ equivalents are GoldNav_PatrolStart, GoldNav_PatrolPause and GoldNav_StopFollowing.

Передайте плоский массив из 1–128 троек координат ног и массив задержек в секундах. Режимы — один проход, цикл или движение туда и обратно. Нумерация точек с нуля. Пауза сохраняет оставшееся время ожидания, на лестнице или в прыжке откладывается до безопасного участка. Для остановки используйте goldnav_stop_following.

### Retreat / Отступление (1.5)
`goldnav_retreat(entity, threat, distance, speed, strict, flags)` or GoldNav_RetreatFrom accepts a request. The result arrives in goldnav_retreat_result(entity, bool:success). Horizontal separation is measured in units. Strict mode requires the requested range. Otherwise a reachable point with increased separation is sufficient. The planner samples up to 14 directions and distances and accounts for risk and travel length. It can miss a viable position outside the samples.

Результат запроса приходит в goldnav_retreat_result. Расстояние измеряется по горизонтали. В строгом режиме необходимо достичь указанной дистанции, иначе достаточно увеличить её. Проверяется до 14 вариантов с учётом длины маршрута и опасности. Выборка может пропустить подходящую точку.

### Tactical movement / Тактическое движение (1.6)
- `goldnav_seek_cover(entity, threat, radius, timeout, speed, flags)` / GoldNav_SeekCover checks up to 24 positions within radius. Torso and eye rays must both be blocked. Distance, risk and exposure affect ranking. The NPC holds cover and checks it every 0.2 seconds. goldnav_cover_result(entity, bool:success) reports arrival or failure.
- `goldnav_formation(entity, leader, shape, role, spacing, speed, flags)` / GoldNav_JoinFormation supports GOLDNAV_COLUMN, GOLDNAV_LINE, GOLDNAV_WEDGE and GOLDNAV_ESCORT. Use consistent spacing (36–256) and shape per group. Lower role numbers take the first slots, ties use entity index. Blocked groups switch to a column and follow up to 128 recorded leader positions. goldnav_formation_compact(entity, bool:compact) reports transitions. Use goldnav_stop_following to leave any tactical mode.

Укрытие проверяется лучами к корпусу и голове. На выбор влияют длина маршрута, риск и видимость на пути. Проверка повторяется каждые 0,2 с. Таймаут в секундах ограничивает занятие позиции. Выборка конечна и может пропустить пригодную позицию.

Строй задаётся каждому участнику отдельно. Используйте один тип и шаг 36–256 для всей группы. Сначала назначаются меньшие номера ролей, затем меньшие индексы. При сужении строй следует колонной по истории движения лидера. После освобождения слотов строй восстанавливается. Остановка через goldnav_stop_following.

### Path scheduling / Приоритет пути (1.7)
`goldnav_set_path_priority(entity, priority)` maps to GoldNav_SetCrowdOption option 3. Range 0–100, default 50. Target tracking adds 20. Each 10 ms in the queue adds one more point. A new destination replaces the NPC’s pending destination while preserving its wait. goldnav_stop_following cancels the entry.

Приоритет от 0 до 100, по умолчанию 50. Преследование добавляет 20, ожидание добавляет единицу за каждые 10 мс. Новая цель заменяет имеющуюся заявку с сохранением времени ожидания. Остановка отменяет заявку.
