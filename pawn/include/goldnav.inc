/* GoldNav — навигация без waypoint-ов для GoldSource/CS 1.6.
 *
 * Подключение в .sma:  #include <goldnav>
 *
 * Требует на сервере:
 *   - goldnav_mm.dll/.so в addons/metamod/dlls/ (прописан в metamod/plugins.ini)
 *   - goldnav_amxx.dll / goldnav_amxx_i386.so в addons/amxmodx/modules/
 *     (в modules.ini прописывать не обязательно — подгрузится сам по #pragma ниже)
 *
 * Навмеш строится автоматически при старте карты и занимает несколько секунд.
 * goldnav_move_to() можно звать сразу — запрос подождёт готовности сам.
 *
 * См. docs/public_api.md в репозитории GoldNav.
 *
 * Автор: Hozon (Telegram: @AmxM0dX)
 */
#if defined _goldnav_included
    #endinput
#endif
#define _goldnav_included

#if AMXX_VERSION_NUM >= 175
    #pragma reqlib goldnav
    #if !defined AMXMODX_NOAUTOLOAD
        #pragma loadlib goldnav
    #endif
#else
    #pragma library goldnav
#endif

/* Хуллы. Движок GoldSource сталкивает entity с картой только четырьмя размерами
 * (по ширине и высоте её bbox), навмеш строится под них:
 *   ширина <= 8             -> POINT    (точка в origin, bbox не участвует)
 *   ширина <= 36, h <= 36   -> DUCKING  (32x32x36)
 *   ширина <= 36, h >  36   -> STANDING (32x32x72)
 *   ширина >  36            -> LARGE    (64x64x64)
 * Делайте bbox своей entity ровно одного из этих размеров (например,
 * mins {-16,-16,0} maxs {16,16,36}) — иначе движок сам подставит ближайший хулл,
 * причём со смещением относительно origin.
 */
#define GOLDNAV_HULL_AUTO     -1   // тот, которым движок сталкивает эту entity
#define GOLDNAV_HULL_POINT    0
#define GOLDNAV_HULL_DUCKING  1
#define GOLDNAV_HULL_STANDING 2
#define GOLDNAV_HULL_LARGE    3

/* Состояние entity (goldnav_get_state, goldnav_move_finished). */
#define GOLDNAV_STATE_IDLE    0   // GoldNav эту entity не ведёт
#define GOLDNAV_STATE_PENDING 1   // ждёт навмеш/путь
#define GOLDNAV_STATE_MOVING  2   // идёт
#define GOLDNAV_STATE_ARRIVED 3   // дошла (или подошла так близко, как возможно)
#define GOLDNAV_STATE_FAILED  4   // пути нет / застряла окончательно

/* Флаги goldnav_move_to. */
#define GOLDNAV_MOVE_NO_TURN  (1<<0)   // не поворачивать entity (angles[1]) по ходу движения
#define GOLDNAV_MOVE_NO_DROP  (1<<1)   // не спрыгивать с уступов выше ступеньки
#define GOLDNAV_MOVE_NO_TOUCH (1<<2)   // не вызывать Touch у entity, в которые упёрлись
#define GOLDNAV_MOVE_EXACT    (1<<3)   // цель недостижима -> FAILED, а не "подойти поближе"

/**
 * Создаёт или обновляет сферическую зону риска на текущей карте.
 *
 * @param id             0 для создания или идентификатор изменяемой зоны.
 * @param center         Координаты центра XYZ на уровне ног.
 * @param radius         Радиус сферы в юнитах.
 * @param penalty        Штраф к стоимости пути внутри сферы, от 0 до 1000000.
 * @param blocked        true запрещает проход через зону.
 * @param lifetime       Время в секундах. При 0 зона действует до удаления или смены карты.
 * @return          Идентификатор зоны или 0 при ошибке.
 */
native goldnav_set_risk(id, const Float:center[3], Float:radius, Float:penalty, bool:blocked = false, Float:lifetime = 0.0);

/**
 * Удаляет зону, заданную через goldnav_set_risk.
 *
 * @param id             Идентификатор зоны.
 * @return          true, если зона удалена.
 */
native bool:goldnav_remove_risk(id);

/**
 * Отправляет entity в точку. Это основной натив: GoldNav сам находит путь, каждый
 * кадр ведёт entity по нему (ступеньки, склоны, обход стен, обход стоящих на пути
 * игроков), перестраивает путь, если entity столкнули, и останавливает её в цели.
 * Повторный вызов просто меняет цель.
 *
 * Entity может быть любой (info_target, func_*, созданная через rg_create_entity
 * и т.п.), кроме игроков. Рекомендуется MOVETYPE_PUSHSTEP: с ним клиент плавно
 * интерполирует движение. GoldNav двигает entity сам (меняет origin) и держит её
 * velocity нулевой.
 *
 * @param entity    Индекс entity.
 * @param goal      Куда идти. Не обязана лежать на полу или быть достижимой:
 *                  entity дойдёт до ближайшего к ней места, куда можно дойти.
 * @param speed     Скорость, юнитов/с.
 * @param hull      GOLDNAV_HULL_*. AUTO — по bbox entity.
 * @param flags     GOLDNAV_MOVE_*.
 * @param run_sequence Индекс анимации бега модели. -1 оставляет управление плагину.
 * @return          true, если запрос принят (итог придёт в goldnav_move_finished);
 *                  false — entity невалидна или это игрок.
 */
native bool:goldnav_move_to(entity, const Float:goal[3], Float:speed = 200.0, hull = GOLDNAV_HULL_AUTO, flags = 0, run_sequence = -1);

/**
 * Останавливает ведение NPC и отменяет ожидающий запрос пути.
 *
 * @param entity         Индекс управляемой entity.
 * @return          1 при передаче команды модулю, 0 при ошибке.
 */
native goldnav_stop_following(entity);

/**
 * Задаёт максимальную высоту прыжка для последующих маршрутов. Учитывается предел
 * goldnav_max_jump.
 *
 * @param entity         Индекс управляемой entity.
 * @param height         Высота в юнитах. При 0 NPC преодолевает только ступени.
 * @return          1 при передаче команды модулю, 0 при ошибке.
 */
native goldnav_set_jump_height(entity, Float:height);

/**
 * Ограничивает горизонтальную дальность прыжка через разрыв. Нужна положительная высота прыжка.
 *
 * @param entity         Индекс управляемой entity.
 * @param length         Дальность в юнитах, от 0 до 512. Ноль отключает прыжки через ямы.
 * @return          1 при передаче команды модулю, 0 при ошибке.
 */
native goldnav_set_jump_length(entity, Float:length);

/**
 * Задаёт допустимую высоту спрыгивания с уступа.
 *
 * @param entity         Индекс управляемой entity.
 * @param height         Высота в юнитах. Отрицательное значение возвращает общий предел goldnav_max_drop.
 * @return          1 при передаче команды модулю, 0 при ошибке.
 */
native goldnav_set_max_drop(entity, Float:height);

/**
 * Читает состояние навигации NPC.
 *
 * @param entity         Индекс управляемой entity.
 * @return          Одно из GOLDNAV_STATE_*. При отсутствии задания — GOLDNAV_STATE_IDLE.
 */
native goldnav_get_state(entity);

/**
 * Проверяет готовность слоя навигации. Для POINT и LARGE первый запрос запускает генерацию.
 *
 * @param hull           Размер корпуса GOLDNAV_HULL_*.
 * @return          true, если слой готов к поиску пути.
 */
native bool:goldnav_is_ready(hull = GOLDNAV_HULL_STANDING);

/**
 * Ищет путь между двумя точками, никого не двигая (например, чтобы нарисовать его
 * или вести бота своими средствами).
 *
 * @param from      Откуда (любая точка; привязывается к полу под ней).
 * @param to        Куда.
 * @param outPath   ПЛОСКИЙ буфер длиной maxLen*3: x0,y0,z0, x1,y1,z1, ...
 *                  Точки — положение "ног" (пол), стартовая точка не включается.
 * @param maxLen    Сколько точек вмещает outPath (не больше 256).
 * @param outLen    Сколько точек записано.
 * @param hull      GOLDNAV_HULL_* (не AUTO).
 * @return          true, если путь найден; false — пути нет или навмеш не готов.
 */
native bool:goldnav_find_path(const Float:from[3], const Float:to[3], Float:outPath[], maxLen, &outLen, hull = GOLDNAV_HULL_STANDING);

/**
 * Ищет путь к текущему положению entity без запуска движения.
 *
 * @param entity         Индекс цели.
 * @param from           Начальная точка XYZ.
 * @param outPath        Плоский выходной буфер из maxLen*3 координат ног, без старта.
 * @param maxLen         Вместимость буфера в точках, до 256.
 * @param outLen         Количество записанных точек.
 * @param hull           Размер корпуса GOLDNAV_HULL_*, кроме AUTO.
 * @return          true, если путь найден.
 */
native bool:goldnav_find_path_to_entity(entity, const Float:from[3], Float:outPath[], maxLen, &outLen, hull = GOLDNAV_HULL_STANDING);

/**
 * Ведёт NPC по точкам из goldnav_find_path. При отклонении перестраивает путь к последней точке.
 *
 * @param entity         Индекс управляемой entity.
 * @param path           Плоский массив из pathLen*3 координат ног XYZ.
 * @param pathLen        Количество точек, от 1 до 4096.
 * @param speed          Скорость движения в юнитах/с.
 * @return          1 при передаче пути модулю, 0 при ошибке входных данных.
 */
native goldnav_move_along_path(entity, const Float:path[], pathLen, Float:speed);

/**
 * Вызывается, когда ведение entity закончилось.
 *
 * @param entity    Индекс entity.
 * @param result    GOLDNAV_STATE_ARRIVED или GOLDNAV_STATE_FAILED.
 */
forward goldnav_move_finished(entity, result);

enum {
    GN_ANIM_IDLE, GN_ANIM_WALK, GN_ANIM_RUN, GN_ANIM_JUMP, GN_ANIM_FALL,
    GN_ANIM_LAND, GN_ANIM_CLIMB, GN_ANIM_CROUCH, GN_ANIM_LEFT, GN_ANIM_RIGHT, GN_ANIM_BACK, GN_ANIM_VAULT, GN_ANIM_SWIM, GN_ANIM_COUNT
};

/**
 * Назначает анимацию модели для выбранного состояния NPC.
 *
 * @param entity         Индекс управляемой entity.
 * @param slot           Состояние GN_ANIM_* из перечисления выше.
 * @param sequence       Индекс sequence в модели. Значение -1 сбрасывает назначение.
 * @param rate           Положительный множитель скорости воспроизведения.
 * @return          true, если настройка применена.
 */
native bool:goldnav_set_animation(entity, slot, sequence, Float:rate = 1.0);

/**
 * Назначает анимацию по имени sequence текущей модели.
 *
 * @param entity         Индекс управляемой entity.
 * @param slot           Состояние GN_ANIM_* из перечисления выше.
 * @param name           Точное имя с учётом регистра, например "run".
 * @param rate           Положительный множитель скорости воспроизведения.
 * @return          true, если настройка применена.
 */
native bool:goldnav_set_animation_name(entity, slot, const name[], Float:rate = 1.0);

/**
 * Подбирает достижимую позицию дальше от угрозы с учётом длины пути и риска. Итог сообщает
 * goldnav_retreat_result.
 *
 * @param entity         Индекс управляемой entity.
 * @param threat         Индекс entity, от которой исходит угроза.
 * @param distance       Желаемая горизонтальная дистанция до угрозы, 16–4096 юнитов.
 * @param speed          Скорость движения в юнитах/с.
 * @param strict         true требует достичь заданной дистанции. При false достаточно увеличить
 *                       расстояние.
 * @param flags          Комбинация флагов GOLDNAV_MOVE_* или 0.
 * @return          true, если запрос принят.
 */
native bool:goldnav_retreat(entity, threat, Float:distance = 384.0, Float:speed = 200.0, bool:strict = false, flags = 0);

/**
 * Сообщает, чем завершилась попытка отступления.
 *
 * @param entity         Индекс управляемой entity.
 * @param success        true, если выполнено условие отступления с учётом strict.
 */
forward goldnav_retreat_result(entity, bool:success);

/**
 * Ищет укрытие, закрывающее корпус и голову от угрозы. После прибытия NPC периодически проверяет
 * укрытие.
 *
 * @param entity         Индекс управляемой entity.
 * @param threat         Индекс entity, от которой исходит угроза.
 * @param radius         Радиус поиска от NPC, 32–4096 юнитов.
 * @param timeout        Время на занятие позиции в секундах, больше 0 и до 3600.
 * @param speed          Скорость движения в юнитах/с.
 * @param flags          Комбинация флагов GOLDNAV_MOVE_* или 0.
 * @return          true, если запрос принят.
 */
native bool:goldnav_seek_cover(entity, threat, Float:radius = 384.0, Float:timeout = 8.0, Float:speed = 200.0, flags = 0);

/**
 * Сообщает о результате занятия укрытия.
 *
 * @param entity         Индекс управляемой entity.
 * @param success        true при успешном занятии укрытия, false при неудаче.
 */
forward goldnav_cover_result(entity, bool:success);

// Права ADMIN_RCON проверяет вызывающий плагин при каждой команде.
enum {
    GN_EDIT_DRAW, GN_EDIT_ADD, GN_EDIT_DELETE, GN_EDIT_MOVE, GN_EDIT_LINK, GN_EDIT_UNLINK,
    GN_EDIT_BLOCK, GN_EDIT_UNBLOCK, GN_EDIT_UNDO, GN_EDIT_DISCARD, GN_EDIT_SAVE, GN_EDIT_LOAD,
    GN_EDIT_DUCK, GN_EDIT_STAND, GN_EDIT_RESIZE
}

/**
 * Применяет операцию редактора к слою 32×32. Плагин обязан проверять ADMIN_RCON при каждом
 * вызове от игрока.
 *
 * @param viewer         Индекс администратора, которому показывается сетка.
 * @param operation      Одна из операций GN_EDIT_* выше.
 * @param a              Первая точка XYZ на полу или центр зоны. Для DRAW — точка прицела.
 * @param b              Вторая точка для LINK, UNLINK и MOVE. Для DRAW — выделение. В остальных случаях
 *                       передайте a.
 * @param radius         Радиус зоны в юнитах для BLOCK и RESIZE, от 4 до 1024.
 * @return          true при выполнении операции. При отказе проверьте готовность сетки, координаты и параметры.
 */
native bool:goldnav_editor(viewer, operation, const Float:a[3], const Float:b[3], Float:radius = 64.0);

#define GOLDNAV_COLUMN 1
#define GOLDNAV_LINE 2
#define GOLDNAV_WEDGE 3
#define GOLDNAV_ESCORT 4

/**
 * Назначает NPC место в строю. При сужении прохода группа временно переходит в колонну.
 *
 * @param entity         Индекс управляемой entity.
 * @param leader         Индекс ведущего.
 * @param shape          Тип строя GOLDNAV_COLUMN, GOLDNAV_LINE, GOLDNAV_WEDGE или GOLDNAV_ESCORT.
 * @param role           Порядок назначения места, от 0 до 255. Меньшие номера идут первыми.
 * @param spacing        Интервал между местами, 36–256 юнитов. Задавайте всей группе одинаковые shape и
 *                       spacing.
 * @param speed          Скорость движения в юнитах/с.
 * @param flags          Комбинация флагов GOLDNAV_MOVE_* или 0.
 * @return          true, если запрос принят.
 */
native bool:goldnav_formation(entity, leader, shape, role = 0, Float:spacing = 64.0, Float:speed = 200.0, flags = 0);

/**
 * Вызывается при изменении режима строя участника.
 *
 * @param entity         Индекс управляемой entity.
 * @param compact        true при переходе в узкую колонну, false при восстановлении строя.
 */
forward goldnav_formation_compact(entity, bool:compact);

#define GOLDNAV_PATROL_ONCE 0
#define GOLDNAV_PATROL_LOOP 1
#define GOLDNAV_PATROL_PINGPONG 2

/**
 * Запускает патрулирование. GoldNav копирует координаты и задержки при вызове.
 *
 * @param entity         Индекс управляемой entity.
 * @param xyz            Плоский массив из count*3 координат ног в порядке x0, y0, z0, x1, y1, z1 и т. д.
 * @param waits          Массив из count задержек в секундах, от 0 до 86400 на точку.
 * @param count          Число точек, от 1 до 128.
 * @param speed          Скорость движения в юнитах/с.
 * @param mode           GOLDNAV_PATROL_ONCE — один проход, GOLDNAV_PATROL_LOOP — по кругу, GOLDNAV_PATROL_PINGPONG — туда и обратно.
 * @param flags          Комбинация флагов GOLDNAV_MOVE_* или 0.
 * @return          true, если запрос принят.
 */
native bool:goldnav_patrol(entity, const Float:xyz[], const Float:waits[], count, Float:speed = 200.0, mode = GOLDNAV_PATROL_ONCE, flags = 0);

/**
 * Ставит патруль на паузу или возобновляет его с сохранением оставшегося ожидания.
 *
 * @param entity         Индекс управляемой entity.
 * @param paused         true для паузы, false для продолжения.
 * @return          true, если удалось изменить состояние патруля.
 */
native bool:goldnav_patrol_pause(entity, bool:paused);

/**
 * NPC достиг очередной точки патруля.
 *
 * @param entity         Индекс управляемой entity.
 * @param point          Индекс точки в массиве маршрута, начиная с 0.
 */
forward goldnav_patrol_point(entity, point);

/**
 * Ограничивает разгон и торможение на земле. Два нуля возвращают обычное управление скоростью.
 *
 * @param entity         Индекс управляемой entity.
 * @param acceleration   Ускорение в юнитах/с², 1–100000.
 * @param braking        Замедление в юнитах/с², 1–100000.
 * @return          true, если настройка применена.
 */
native bool:goldnav_set_acceleration(entity, Float:acceleration, Float:braking);

/**
 * Разрешает автоматически уменьшать корпус 32×32×72 до 32×32×36 под препятствием. NPC встаёт при
 * достаточном просвете.
 *
 * @param entity         Индекс управляемой entity.
 * @param enabled        true включает приседание, false запрашивает возврат к полному росту.
 * @return          true, если настройка применена.
 */
native bool:goldnav_set_auto_crouch(entity, bool:enabled);

/**
 * Управляет локальным обходом соседних агентов во время движения.
 *
 * @param entity         Индекс управляемой entity.
 * @param enabled        true включает обход, false отключает.
 * @return          true, если настройка применена.
 */
native bool:goldnav_set_avoidance(entity, bool:enabled);

/**
 * Задаёт желаемую дистанцию между центрами NPC при обходе с учётом габаритов корпуса.
 *
 * @param entity         Индекс управляемой entity.
 * @param distance       Расстояние в юнитах, от 0 до 256.
 * @return          true, если настройка применена.
 */
native bool:goldnav_set_personal_space(entity, Float:distance);

/**
 * Задаёт приоритет запроса пути в очереди. Длительное ожидание повышает фактический приоритет.
 *
 * @param entity         Индекс управляемой entity.
 * @param priority       От 0 до 100, по умолчанию 50. Большие значения обслуживаются раньше.
 * @return          true, если настройка применена.
 */
native bool:goldnav_set_path_priority(entity, priority);

/**
 * Определяет, насколько охотно NPC уступает дорогу при сближении.
 *
 * @param entity         Индекс управляемой entity.
 * @param priority       От 0 до 100. Чем выше значение, тем меньше NPC отклоняется от курса.
 * @return          true, если настройка применена.
 */
native bool:goldnav_set_avoidance_priority(entity, priority);

/**
 * Занимает свободную позицию вокруг цели и перестраивается вслед за ней. Вызывайте для каждого
 * участника.
 *
 * @param entity         Индекс управляемой entity.
 * @param target         Индекс цели.
 * @param radius         Желаемый радиус окружения в юнитах, 1–4096. При нехватке места кольцо
 *                       расширяется.
 * @param speed          Скорость движения в юнитах/с.
 * @param flags          Комбинация флагов GOLDNAV_MOVE_* или 0.
 * @return          true, если запрос принят.
 */
native bool:goldnav_surround_entity(entity, target, Float:radius = 80.0, Float:speed = 200.0, flags = 0);

/**
 * Следует за целью, останавливается вблизи неё и возобновляет движение, когда цель удаляется.
 *
 * @param entity         Индекс управляемой entity.
 * @param target         Индекс цели.
 * @param speed          Скорость движения в юнитах/с.
 * @param stop_distance  Дистанция остановки у цели в юнитах, от 0.
 * @param flags          Комбинация флагов GOLDNAV_MOVE_* или 0.
 * @return          true, если запрос принят.
 */
native bool:goldnav_follow_entity(entity, target, Float:speed = 200.0, Float:stop_distance = 48.0, flags = 0);

/**
 * Записывает рассчитанную GoldNav скорость движения, включая вертикальную составляющую.
 *
 * @param entity         Индекс управляемой entity.
 * @param velocity       Выходной вектор XYZ в юнитах/с. При отсутствии движения заполняется нулями.
 * @return          true для существующей entity.
 */
native bool:goldnav_get_velocity(entity, Float:velocity[3]);

/**
 * Возвращает длину вектора скорости GoldNav.
 *
 * @param entity         Индекс управляемой entity.
 * @return          Скорость в юнитах/с или 0.0 при отсутствии движения.
 */
native Float:goldnav_get_speed(entity);

/**
 * Суммирует длины оставшихся участков маршрута с учётом дистанции остановки.
 *
 * @param entity         Индекс управляемой entity.
 * @return          Остаток пути в юнитах или 0.0 при отсутствии активного пути.
 */
native Float:goldnav_get_remaining_distance(entity);

/**
 * Записывает ближайшую следующую точку текущего маршрута.
 *
 * @param entity         Индекс управляемой entity.
 * @param point          Выходной массив XYZ на уровне ног.
 * @return          true при наличии точки. Иначе возвращает false и записывает нули.
 */
native bool:goldnav_get_next_point(entity, Float:point[3]);

/**
 * Проверяет состояние прыжка.
 *
 * @param entity         Индекс управляемой entity.
 * @return          true, пока NPC выполняет прыжок.
 */
native bool:goldnav_is_jumping(entity);

/**
 * Проверяет движение по лестнице.
 *
 * @param entity         Индекс управляемой entity.
 * @return          true во время подъёма или спуска по лестнице.
 */
native bool:goldnav_is_climbing(entity);

/**
 * Проверяет недавнее застревание NPC.
 *
 * @param entity         Индекс управляемой entity.
 * @return          true в течение 0,5 секунды после обнаружения застревания.
 */
native bool:goldnav_is_stuck(entity);

/**
 * Проверяет фактическое движение по вектору скорости GoldNav.
 *
 * @param entity         Индекс управляемой entity.
 * @return          true, если скорость превышает 0,1 юнита/с.
 */
native bool:goldnav_is_moving(entity);

/**
 * Записывает статистику навигации по ссылке. Счётчики могут пересекаться.
 *
 * @param moving         Число агентов в состоянии движения без ожидания у цели.
 * @param pending        Число агентов, ожидающих путь.
 * @param following      Число агентов с целью-entity, включая ожидающих.
 * @param nodes          Сумма узлов по слоям навигации.
 * @param paths          Накопленное число расчётов пути.
 * @param avg_ms         Среднее время обработки GoldNav за кадр в миллисекундах.
 * @return          1 после записи статистики или 0 при недоступности API.
 */
native goldnav_get_stats(&moving, &pending, &following, &nodes, &paths, &Float:avg_ms);

/**
 * NPC начал движение по принятому маршруту.
 *
 * @param entity         Индекс управляемой entity.
 */
forward goldnav_move_started(entity);

/**
 * NPC начал прыжок.
 *
 * @param entity         Индекс управляемой entity.
 */
forward goldnav_jump_started(entity);

/**
 * NPC приземлился после прыжка или падения.
 *
 * @param entity         Индекс управляемой entity.
 * @param height         Перепад от верхней точки траектории до места приземления в юнитах.
 */
forward goldnav_landed(entity, Float:height);

/**
 * NPC начал подъём или спуск по лестнице.
 *
 * @param entity         Индекс управляемой entity.
 * @param ladder         Идентификатор лестницы на карте.
 */
forward goldnav_ladder_started(entity, ladder);

/**
 * NPC закончил движение по лестнице.
 *
 * @param entity         Индекс управляемой entity.
 * @param ladder         Идентификатор лестницы на карте.
 */
forward goldnav_ladder_finished(entity, ladder);

/**
 * GoldNav обнаружил застревание NPC. После этого возможен повторный поиск пути.
 *
 * @param entity         Индекс управляемой entity.
 * @param obstacle       Индекс препятствия или 0 для мира либо неизвестной причины.
 */
forward goldnav_stuck(entity, obstacle);

/**
 * GoldNav построил новый маршрут для уже начатого движения.
 *
 * @param entity         Индекс управляемой entity.
 */
forward goldnav_path_recalculated(entity);

/**
 * Цель стала недоступной, например после удаления entity.
 *
 * @param entity         Индекс управляемой entity.
 * @param target         Прежний индекс цели. Слот уже может быть занят другой entity.
 */
forward goldnav_target_lost(entity, target);

/**
 * Автоматическое приседание изменило размеры корпуса NPC.
 *
 * @param entity         Индекс управляемой entity.
 * @param crouched       true после приседания, false после возвращения в полный рост.
 */
forward goldnav_crouch_changed(entity, bool:crouched);

/**
 * GoldNav обнаружил новое препятствие на пути NPC.
 *
 * @param entity         Индекс управляемой entity.
 * @param obstacle       Индекс препятствия или 0 для мира либо неизвестной причины.
 */
forward goldnav_obstacle_detected(entity, obstacle);

/**
 * Длительность смены стойки для auto_crouch (0..1 с). Ноль возвращает мгновенную смену.
 *
 * @param entity NPC с включённым goldnav_set_auto_crouch. На время перехода шаг приостанавливается.
 * @param seconds Секунды на полный переход, 0 отключает сглаживание.
 * @return true при сохранении настройки.
 */
native bool:goldnav_smooth_crouch(entity, Float:seconds=0.18);

/**
 * Заполняет свободные слоты по именам sequence текущей модели. false удаляет только автоматически назначенные слоты.
 *
 * @param entity Индекс NPC. Повторите после замены модели.
 * @param enabled true ищет известные имена, false очищает автоматические слоты.
 * @return true при новом совпадении или отключении.
 */
native bool:goldnav_auto_animation(entity, bool:enabled=true);

/**
 * При движении разворачивает корпус к target, включая ход назад. target=0 отключает режим.
 *
 * @param entity Индекс NPC. Слоты LEFT, RIGHT и BACK необязательны.
 * @param target Индекс цели или 0 для обычного поворота.
 * @return true при смене режима.
 */
native bool:goldnav_strafe(entity, target);

/**
 * Перелезает к точке у ног за препятствием. height задаёт предел подъёма. Отмена через goldnav_stop_following.
 *
 * @param entity NPC с границами ±16, ±16, ±36.
 * @param landing Координаты пола в пределах 256 юнитов.
 * @param height Предел подъёма дуги в юнитах (8..160).
 * @param speed Горизонтальная скорость в юнитах/с (0..600, исключая 0).
 * @return true при старте. Итог в goldnav_move_finished.
 */
native bool:goldnav_vault(entity, const Float:landing[3], Float:height=80.0, Float:speed=160.0);

/**
 * Плывёт к координатам центра корпуса в воде, включая погружение и подъём. Отмена через goldnav_stop_following.
 *
 * @param entity NPC с границами ±16, ±16, ±36.
 * @param goal Конец свободного прямого отрезка до 2048 юнитов в воде.
 * @param speed Скорость в юнитах/с (0..600, исключая 0).
 * @return true при старте. Итог в goldnav_move_finished.
 */
native bool:goldnav_swim_to(entity, const Float:goal[3], Float:speed=100.0);

/**
 * Синхронизирует фазу шага с пройденным расстоянием, включая run_sequence.
 * @param entity Индекс NPC. В модели нужна длина цикла linearmovement, иначе используется FPS.
 * @param enabled true включает, false возвращает прежний темп. Для автоматически найденных слотов синхронизация включена при подборе.
 * @return true при сохранении режима. Множитель rate=1.0 даёт один цикл на длину шага модели.
 */
native bool:goldnav_sync_gait(entity, bool:enabled=true);

/**
 * Активирует func_door или func_door_rotating. Разовый вызов.
 * @param entity Индекс NPC.
 * @param door Индекс объекта на карте.
 * @param reach Дистанция до поверхности в юнитах (1..192), нужна прямая видимость.
 * @return true при отправке действия, состояние объекта проверяйте отдельно.
 */
native bool:goldnav_open_door(entity, door, Float:reach=80.0);

/**
 * Нажимает func_button или func_rot_button. Разовый вызов.
 * @param entity Индекс NPC.
 * @param button Индекс объекта на карте.
 * @param reach Дистанция до поверхности в юнитах (1..192), нужна прямая видимость.
 * @return true при отправке действия, состояние объекта проверяйте отдельно.
 */
native bool:goldnav_press_button(entity, button, Float:reach=80.0);

/**
 * Запрашивает атаку func_breakable через goldnav_break_requested без нанесения урона. Разовый вызов.
 * @param entity Индекс NPC.
 * @param obstacle Индекс объекта на карте.
 * @param reach Дистанция до поверхности в юнитах (1..192), нужна прямая видимость.
 * @return true при отправке действия, состояние объекта проверяйте отдельно.
 */
native bool:goldnav_break_obstacle(entity, obstacle, Float:reach=80.0);

/**
 * Вызывает платформу у шахты, ждёт, заходит, едет и выходит к цели.
 * @param entity NPC рядом с краем платформы.
 * @param lift Индекс вертикального func_plat, func_platrot или func_train.
 * @param exitPoint Координаты пола на выходе.
 * @param timeout Секунды до отказа (0..120, больше нуля).
 * @param speed Скорость подхода и выхода (1..600 юнитов/с).
 * @return true при старте. Отмена через goldnav_stop_following.
 */
native bool:goldnav_ride_lift(entity, lift, const Float:exitPoint[3], Float:timeout=15.0, Float:speed=140.0);

/**
 * Ведёт через указанный trigger_teleport. Нужны FL_MONSTER у NPC и разрешение для монстров на карте.
 * @param entity Индекс NPC.
 * @param trigger Индекс работающего телепорта с target.
 * @param goal Конечные координаты пола после телепорта.
 * @param speed Скорость в юнитах/с (1..600).
 * @param timeout Секунды на вход и телепортацию (до 120).
 * @return true при запуске. Отмена через goldnav_stop_following.
 */
native bool:goldnav_via_teleport(entity, trigger, const Float:goal[3], Float:speed=180.0, Float:timeout=15.0);

/**
 * Строит разовый маршрут через ручное соединение двух участков.
 * @param entity Индекс NPC.
 * @param entry Точка входа у ног.
 * @param destination Ожидаемая точка выхода у ног.
 * @param goal Конечная точка на полу.
 * @param action Положительный код для goldnav_link_started.
 * @param speed Скорость в юнитах/с (1..600).
 * @param timeout Секунды на подход и действие (до 120).
 * @return true при старте. Отмена через goldnav_stop_following.
 */
native bool:goldnav_via_link(entity, const Float:entry[3], const Float:destination[3], const Float:goal[3], action, Float:speed=180.0, Float:timeout=15.0);

/**
 * NPC дошёл до начала ручного перехода. Переместите его к destination
 * своим действием. Модуль продолжит путь в радиусе 32 юнитов от выхода.
 * @param entity Индекс NPC.
 * @param action Код из goldnav_via_link. Для отмены вызовите goldnav_stop_following.
 */
forward goldnav_link_started(entity, action);

/**
 * Синхронный запрос атаки. Проверку урона и сам удар выполняет ваш плагин.
 * @param entity Индекс NPC.
 * @param obstacle Видимый func_breakable в радиусе атаки.
 */
forward goldnav_break_requested(entity, obstacle);

/**
 * При блокировке пути дверью отправляет Use вместо обычного касания.
 * @param entity Индекс NPC. GOLDNAV_MOVE_NO_TOUCH запрещает активацию.
 * @param enabled false отключает автоматический Use.
 * @return true при сохранении режима.
 */
native bool:goldnav_auto_doors(entity, bool:enabled=true);

/**
 * Преследует с пересчётом точки встречи по горизонтальной скорости цели.
 * @param entity Индекс NPC.
 * @param target Индекс цели.
 * @param speed Скорость погони в юнитах/с (1..600).
 * @param horizon Предел прогноза в секундах (0..8).
 * @param stop Радиус остановки в юнитах.
 * @return true при старте. Отмена через goldnav_stop_following.
 */
native bool:goldnav_intercept(entity, target, Float:speed=200.0, Float:horizon=2.0, Float:stop=48.0);

/**
 * Учитывает повторные застревания в радиусе 48 юнитов только для данного NPC.
 * @param entity Индекс NPC.
 * @param enabled false очищает память и отключает обучение.
 * @param threshold Число застреваний до штрафа (1..10).
 * @param ttl Срок памяти с последнего случая в секундах (1..3600).
 * @param penalty Добавочная стоимость пути (1..10000).
 * @return true при сохранении настроек. Действует при следующем планировании.
 */
native bool:goldnav_adaptive(entity, bool:enabled, threshold=2, Float:ttl=60.0, Float:penalty=320.0);
