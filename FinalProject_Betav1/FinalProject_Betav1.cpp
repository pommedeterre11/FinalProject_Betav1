#include <SFML/Graphics.hpp>
#include <SFPhysics.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <queue>
#include <string>
#include <vector>
#include <list>
#include <sstream>

using namespace sf;
using namespace sfp;

namespace
{
    const int TILE = 28;
    const int COLS = 21;
    const int ROWS = 21;
    const int HUD_HEIGHT = 64;
    const int WINDOW_WIDTH = COLS * TILE;
    const int WINDOW_HEIGHT = ROWS * TILE + HUD_HEIGHT;

    const float PLAYER_SPEED = 145.0f;
    const float GHOST_SPEED = 105.0f;
    const float POWER_DURATION = 7.0f;
    const float SPEED_DURATION = 6.0f;

    // # = wall, . = dot, o = power-up, space = empty path
    const std::vector<std::string> LEVEL =
    {
        "#####################",
        "#s........#.........#",
        "#.###.###.#.###.###.#",
        "#o#...#... ...#...#o#",
        "#.###.#.#####.#.###.#",
        "#.....#...#...#.....#",
        "#####.###.#.###.#####",
        "    #.#.......#.#    ",
        "#####.#.## ##.#.#####",
        "     ...#G#...       ",
        "#####.#.#####.#.#####",
        "    #.#.......#.#    ",
        "#####.#.#####.#.#####",
        "#.........#.........#",
        "#.###.###.#.###.###.#",
        "#o..#.....P.....#..o#",
        "###.#.#.#####.#.#.###",
        "#.....#...#...#.....#",
        "#.#######.#.#######.#",
        "#...................#",
        "#####################"
    };

    struct Ghost
    {
        Vector2i cell;
        Vector2f position;
        Color color;
        float moveTimer = 0.0f;
        int bodyIndex = 0;
    };

    Vector2f cellCenter(Vector2i c)
    {
        return Vector2f(c.x * TILE + TILE / 2.0f,
            HUD_HEIGHT + c.y * TILE + TILE / 2.0f);
    }

    bool inside(Vector2i c)
    {
        return c.x >= 0 && c.x < COLS && c.y >= 0 && c.y < ROWS;
    }

    bool isWall(const std::vector<std::string>& map, Vector2i c)
    {
        return !inside(c) || map[c.y][c.x] == '#';
    }

    Vector2i directionFromKey(Keyboard::Key key)
    {
        if (key == Keyboard::Left || key == Keyboard::A)  return Vector2i(-1, 0);
        if (key == Keyboard::Right || key == Keyboard::D) return Vector2i(1, 0);
        if (key == Keyboard::Up || key == Keyboard::W)    return Vector2i(0, -1);
        if (key == Keyboard::Down || key == Keyboard::S)  return Vector2i(0, 1);
        return Vector2i(0, 0);
    }

    std::vector<Vector2i> shortestPath(const std::vector<std::string>& map,
        Vector2i start, Vector2i goal)
    {
        std::vector<std::vector<Vector2i>> previous(
            ROWS, std::vector<Vector2i>(COLS, Vector2i(-1, -1)));
        std::queue<Vector2i> q;
        q.push(start);
        previous[start.y][start.x] = start;

        const Vector2i dirs[4] = {
            Vector2i(1, 0), Vector2i(-1, 0),
            Vector2i(0, 1), Vector2i(0, -1)
        };

        while (!q.empty())
        {
            Vector2i current = q.front();
            q.pop();

            if (current == goal) break;

            for (const auto& d : dirs)
            {
                Vector2i next(current.x + d.x, current.y + d.y);
                if (!inside(next) || isWall(map, next)) continue;
                if (previous[next.y][next.x].x != -1) continue;
                previous[next.y][next.x] = current;
                q.push(next);
            }
        }

        if (previous[goal.y][goal.x].x == -1) return {};

        std::vector<Vector2i> path;
        Vector2i p = goal;
        while (p != start)
        {
            path.push_back(p);
            p = previous[p.y][p.x];
        }
        std::reverse(path.begin(), path.end());
        return path;
    }
}

class PacmanGame
{
public:

    PacmanGame()
        : window(VideoMode(WINDOW_WIDTH, WINDOW_HEIGHT), "Pac-Man - CGT 215"),
        physicsWorld(Vector2f(0.0f, 0.0f))
    {
        window.setFramerateLimit(60);
        std::srand(static_cast<unsigned int>(std::time(nullptr)));

        if (!font.loadFromFile("C:/Windows/Fonts/arial.ttf"))
        {
            hasFont = false;
        }

        // Start on the introduction screen.
        state = State::Menu;
    }


    void run()
    {
        Clock clock;
        while (window.isOpen())
        {
            float dt = std::min(clock.restart().asSeconds(), 0.05f);
            handleEvents();

            if (state == State::Playing)
                update(dt);

            draw();
        }
    }

private:
    enum class State { Menu, Playing, Paused, GameOver, Won };

    RenderWindow window;
    World physicsWorld;
    Font font;
    bool hasFont = true;
    bool physicsBuilt = false;

    State state = State::Menu;
    std::vector<std::string> map;
    std::list<PhysicsRectangle> wallBodies;
    PhysicsCircle playerBody;
    std::list<PhysicsCircle> ghostBodies;

    Vector2f playerPosition;
    Vector2i playerCell;
    Vector2i currentDirection = Vector2i(0, 0);
    Vector2i requestedDirection = Vector2i(0, 0);

    std::vector<Ghost> ghosts;
    int score = 0;
    int dotsRemaining = 0;
    int lives = 3;
    float powerTimer = 0.0f;
    float speedTimer = 0.0f;
    float ghostDecisionTimer = 0.0f;
    float animationTimer = 0.0f;

    void resetGame()
    {
        map = LEVEL;
        score = 0;
        lives = 3;
        powerTimer = 0.0f;
        speedTimer = 0.0f;
        currentDirection = Vector2i(0, 0);
        requestedDirection = Vector2i(0, 0);
        state = State::Playing;
        if (!physicsBuilt)
        {
            buildPhysicsWorld();
            physicsBuilt = true;
        }
        resetActors();
        countDots();
    }

    void buildPhysicsWorld()
    {
        // SFPhysics 2.3.2 world: static maze bodies plus manually controlled actors.
        // The game uses tile-based movement/pathfinding for deterministic arcade controls.
        for (int y = 0; y < ROWS; ++y)
        {
            for (int x = 0; x < COLS; ++x)
            {
                if (map[y][x] == '#')
                {
                    wallBodies.emplace_back();
                    PhysicsRectangle& wall = wallBodies.back();
                    wall.setSize(Vector2f(static_cast<float>(TILE), static_cast<float>(TILE)));
                    wall.setCenter(cellCenter(Vector2i(x, y)));
                    wall.setStatic(true);
                    physicsWorld.AddPhysicsBody(wall);
                }
            }
        }

        playerBody.setSize(Vector2f(20.0f, 20.0f));
        playerBody.setStatic(true);
        physicsWorld.AddPhysicsBody(playerBody);

        for (int i = 0; i < 4; ++i)
        {
            ghostBodies.emplace_back();
            ghostBodies.back().setSize(Vector2f(21.0f, 21.0f));
            ghostBodies.back().setStatic(true);
physicsWorld.AddPhysicsBody(ghostBodies.back());
        }
    }

    void resetActors()
    {
        playerCell = Vector2i(10, 15);
        playerPosition = cellCenter(playerCell);
        playerBody.setCenter(playerPosition);

        ghosts.clear();
        const Color colors[4] = {
            Color(245, 65, 65), Color(255, 145, 210),
            Color(70, 220, 240), Color(255, 160, 55)
        };
        const Vector2i starts[4] = {
            Vector2i(6, 9),
            Vector2i(7, 9),
            Vector2i(12, 9),
            Vector2i(13, 9)
        };

        int i = 0;
        for (const auto& start : starts)
        {
            Ghost g;
            g.cell = start;
            g.position = cellCenter(start);
            g.color = colors[i];
            g.bodyIndex = i;
            ghosts.push_back(g);
            auto it = ghostBodies.begin();
            std::advance(it, i);
            it->setCenter(g.position);
            ++i;
        }
    }

    void countDots()
    {
        dotsRemaining = 0;
        for (const auto& row : map)
            for (char c : row)
                if (c == '.' || c == 'o') ++dotsRemaining;
    }


    void handleEvents()
    {
        Event event;

        while (window.pollEvent(event))
        {
            if (event.type == Event::Closed)
                window.close();

            if (event.type == Event::KeyPressed)
            {
                Keyboard::Key key = event.key.code;

                // ESC returns to menu or closes the game.
                if (key == Keyboard::Escape)
                {
                    if (state == State::Playing ||
                        state == State::Paused)
                    {
                        state = State::Menu;
                    }
                    else
                    {
                        window.close();
                    }

                    continue;
                }

                // Start the game from the menu.
                if (state == State::Menu &&
                    (key == Keyboard::Enter ||
                        key == Keyboard::Space))
                {
                    resetGame();
                    continue;
                }
                

                // Restart after winning or losing.
                if ((state == State::GameOver ||
                    state == State::Won) &&
                    (key == Keyboard::Enter ||
                        key == Keyboard::Space))
                {
                    resetGame();
                    continue;
                }

                // Pause the game.
                if (state == State::Playing)
                {
                    if (key == Keyboard::P ||
                        key == Keyboard::Space)
                    {
                        state = State::Paused;
                        continue;
                    }

                    Vector2i d = directionFromKey(key);

                    if (d != Vector2i(0, 0))
                        requestedDirection = d;
                }

                // Resume the game.
                else if (state == State::Paused)
                {
                    if (key == Keyboard::P ||
                        key == Keyboard::Space)
                    {
                        state = State::Playing;
                    }
                }
            }
        }
    }


    bool canMoveTo(Vector2f position) const
    {
        // Test the four corners of the player's small collision box against maze tiles.
        const float radius = 9.0f;
        Vector2f corners[4] = {
            Vector2f(position.x - radius, position.y - radius),
            Vector2f(position.x + radius, position.y - radius),
            Vector2f(position.x - radius, position.y + radius),
            Vector2f(position.x + radius, position.y + radius)
        };

        for (const auto& p : corners)
        {
            int x = static_cast<int>(std::floor(p.x / TILE));
            int y = static_cast<int>(std::floor((p.y - HUD_HEIGHT) / TILE));
            if (x < 0 || x >= COLS || y < 0 || y >= ROWS || map[y][x] == '#')
                return false;
        }
        return true;
    }

    void updatePlayer(float dt)
    {
        float speed = PLAYER_SPEED;
        if (speedTimer > 0.0f) speed *= 1.55f;

        // Snap at tile centers so turns are reliable and do not cut through walls.
        Vector2f target = cellCenter(playerCell);
        Vector2f delta = target - playerPosition;
        if (std::abs(delta.x) < 2.0f && std::abs(delta.y) < 2.0f)
        {
            playerPosition = target;
            if (requestedDirection != Vector2i(0, 0))
            {
                Vector2i next(playerCell.x + requestedDirection.x,
                    playerCell.y + requestedDirection.y);
                if (!isWall(map, next))
                    currentDirection = requestedDirection;
            }

            Vector2i next(playerCell.x + currentDirection.x,
                playerCell.y + currentDirection.y);
            if (currentDirection != Vector2i(0, 0) && !isWall(map, next))
                playerCell = next;
            else
                currentDirection = Vector2i(0, 0);
        }
        else
        {
            Vector2f direction = delta;
            float length = std::sqrt(direction.x * direction.x + direction.y * direction.y);
            if (length > 0.0f)
            {
                direction /= length;
                float step = std::min(length, speed * dt);
                playerPosition += direction * step;
            }
        }

        // Keep the physics representation synchronized with the visible actor.
        playerBody.setCenter(playerPosition);
        animationTimer += dt;
    }

    
void updateGhosts(float dt)
{
    for (auto& ghost : ghosts)
    {
        // Find the center of the ghost's current target tile.
        Vector2f target = cellCenter(ghost.cell);
        Vector2f delta = target - ghost.position;

        float distance = std::sqrt(
            delta.x * delta.x + delta.y * delta.y
        );

        // If the ghost has reached its target tile,
        // calculate its next destination.
        if (distance < 1.0f)
        {
            ghost.position = target;

            std::vector<Vector2i> path =
                shortestPath(map, ghost.cell, playerCell);

            if (!path.empty())
            {
                ghost.cell = path.front();
            }

            target = cellCenter(ghost.cell);
            delta = target - ghost.position;

            distance = std::sqrt(
                delta.x * delta.x + delta.y * delta.y
            );
        }

        // Move the ghost toward its destination.
        if (distance > 0.1f)
        {
            Vector2f direction = delta / distance;

            // Give each ghost a slightly different speed.
            float ghostSpeeds[4] = {
                GHOST_SPEED,
                GHOST_SPEED * 0.85f,
                GHOST_SPEED * 1.10f,
                GHOST_SPEED * 0.95f
            };

            float speed = ghostSpeeds[ghost.bodyIndex];

            if (powerTimer > 0.0f)
                speed *= 0.55f;

            float step = std::min(distance, speed * dt);

            ghost.position += direction * step;
        }

        // Synchronize the SFPhysics body.
        auto body = ghostBodies.begin();
        std::advance(body, ghost.bodyIndex);

        body->setCenter(ghost.position);
    }
}


    void collectAtPlayer()
    {
        int x = playerCell.x;
        int y = playerCell.y;
        if (!inside(playerCell)) return;

        char& tile = map[y][x];
        if (tile == '.')
        {
            tile = ' ';
            score += 10;
            --dotsRemaining;
        }
        else if (tile == 'o')
        {
            tile = ' ';
            score += 50;
            --dotsRemaining;
            powerTimer = POWER_DURATION;
        }
        else if (tile == 's')
        {
            tile = ' ';
            speedTimer = SPEED_DURATION;
        }

        if (dotsRemaining <= 0)
        {
            // Proposal requirement: reset the map and place ghosts back in the center.
            map = LEVEL;
            countDots();
            resetActors();
        }
    }

    void checkGhostCollisions()
    {
        for (const auto& ghost : ghosts)
        {
            float dx = playerPosition.x - ghost.position.x;
            float dy = playerPosition.y - ghost.position.y;
            if (dx * dx + dy * dy < 20.0f * 20.0f)
            {
                if (powerTimer > 0.0f)
                {
                    score += 200;
                    resetActors();
                }
                else
                {
                    --lives;
                    if (lives <= 0)
                        state = State::GameOver;
                    else
                    {
                        resetActors();
                        currentDirection = Vector2i(0, 0);
                        requestedDirection = Vector2i(0, 0);
                    }
                }
                return;
            }
        }
    }

    void update(float dt)
    {
        if (powerTimer > 0.0f) powerTimer = std::max(0.0f, powerTimer - dt);
        if (speedTimer > 0.0f) speedTimer = std::max(0.0f, speedTimer - dt);

        updatePlayer(dt);
        updateGhosts(dt);
        collectAtPlayer();
        checkGhostCollisions();

        // SFPhysics update call required by the library's world simulation.
        // physicsWorld.UpdatePhysics(static_cast<unsigned long>(dt * 1000.0f));
    }

    void drawText(const std::string& value, float x, float y, unsigned int size,
        Color color = Color::White)
    {
        if (!hasFont) return;
        Text text(value, font, size);
        text.setFillColor(color);
        text.setPosition(x, y);
        window.draw(text);
    }

    void draw()
    {
        window.clear(Color(5, 5, 25));

        if (state == State::Menu)
        {
            drawText("PAC-MAN", 205, 180, 52, Color::Yellow);
            drawText("CGT 215 FINAL PROJECT", 185, 250, 22);
            drawText("Arrow keys or WASD to move", 160, 330, 20);
            drawText("Collect dots. Avoid the ghosts.", 145, 365, 20);
            drawText("Power dots make ghosts vulnerable.", 120, 400, 20);
            drawText("Press ENTER to start", 185, 470, 24, Color::Yellow);
        }
        else
        {
            // HUD
            RectangleShape hud(Vector2f(static_cast<float>(WINDOW_WIDTH),
                static_cast<float>(HUD_HEIGHT)));
            hud.setFillColor(Color(18, 18, 45));
            window.draw(hud);

            std::ostringstream scoreText;
            scoreText << "SCORE: " << score;
            drawText(scoreText.str(), 12, 17, 20, Color::White);

            std::ostringstream livesText;
            livesText << "LIVES: " << lives;
            drawText(livesText.str(), 225, 17, 20, Color::White);

            if (powerTimer > 0.0f)
                drawText("POWER!", 405, 17, 20, Color(80, 220, 255));
            if (speedTimer > 0.0f)
                drawText("SPEED!", 520, 17, 20, Color(100, 255, 120));

            // Maze and collectibles
            for (int y = 0; y < ROWS; ++y)
            {
                for (int x = 0; x < COLS; ++x)
                {
                    Vector2f pos(static_cast<float>(x * TILE),
                        static_cast<float>(HUD_HEIGHT + y * TILE));

                    if (map[y][x] == '#')
                    {
                        RectangleShape wall(Vector2f(TILE - 2.0f, TILE - 2.0f));
                        wall.setPosition(pos.x + 1.0f, pos.y + 1.0f);
                        wall.setFillColor(Color(20, 55, 210));
                        wall.setOutlineThickness(1.0f);
                        wall.setOutlineColor(Color(70, 130, 255));
                        window.draw(wall);
                    }
                    else if (map[y][x] == '.')
                    {
                        CircleShape dot(3.0f);
                        dot.setOrigin(3.0f, 3.0f);
                        dot.setPosition(pos.x + TILE / 2.0f, pos.y + TILE / 2.0f);
                        dot.setFillColor(Color(255, 220, 170));
                        window.draw(dot);
                    }
                    else if (map[y][x] == 'o')
                    {
                        CircleShape power(7.0f);
                        power.setOrigin(7.0f, 7.0f);
                        power.setPosition(pos.x + TILE / 2.0f, pos.y + TILE / 2.0f);
                        power.setFillColor(Color::White);
                        window.draw(power);
                    }
                }
            }

            // Player: yellow circle with a simple animated mouth wedge.
            CircleShape player(11.0f, 30);
            player.setOrigin(11.0f, 11.0f);
            player.setPosition(playerPosition);
            player.setFillColor(Color::Yellow);
            window.draw(player);

            // Small black mouth triangle gives the circle a Pac-Man appearance.
            ConvexShape mouth;
            mouth.setPointCount(3);
            mouth.setPoint(0, Vector2f(0.0f, 0.0f));
            mouth.setPoint(1, Vector2f(13.0f, -7.0f));
            mouth.setPoint(2, Vector2f(13.0f, 7.0f));
            mouth.setFillColor(Color(5, 5, 25));
            mouth.setPosition(playerPosition);
            if (currentDirection.x < 0) mouth.setRotation(180.0f);
            else if (currentDirection.y < 0) mouth.setRotation(270.0f);
            else if (currentDirection.y > 0) mouth.setRotation(90.0f);
            window.draw(mouth);

            // Ghosts
            for (const auto& ghost : ghosts)
            {
                CircleShape body(11.0f, 24);
                body.setOrigin(11.0f, 11.0f);
                body.setPosition(ghost.position);
                body.setFillColor(powerTimer > 0.0f ? Color(40, 70, 230) : ghost.color);
                window.draw(body);

                CircleShape eye(3.0f);
                eye.setFillColor(Color::White);
                eye.setPosition(ghost.position.x - 5.0f, ghost.position.y - 4.0f);
                window.draw(eye);
                eye.setPosition(ghost.position.x + 2.0f, ghost.position.y - 4.0f);
                window.draw(eye);

                CircleShape pupil(1.5f);
                pupil.setFillColor(Color::Black);
                pupil.setPosition(ghost.position.x - 4.0f, ghost.position.y - 3.0f);
                window.draw(pupil);
                pupil.setPosition(ghost.position.x + 3.0f, ghost.position.y - 3.0f);
                window.draw(pupil);
            }

            if (state == State::Paused)
            {
                // Dark transparent overlay.
                RectangleShape overlay(
                    Vector2f(
                        static_cast<float>(WINDOW_WIDTH),
                        static_cast<float>(ROWS * TILE)
                    )
                );

                overlay.setPosition(0, HUD_HEIGHT);
                overlay.setFillColor(Color(0, 0, 0, 190));

                window.draw(overlay);

                // Pause message.
                drawText("PAUSED", 220, 290, 42, Color::Yellow);

                drawText("Press P or SPACE to resume",
                    125, 355, 22, Color::White);

                drawText("Press ESC to return to menu",
                    130, 400, 18, Color(180, 180, 180));
            }

            if (state == State::GameOver)
            {
                drawText("GAME OVER", 205, 300, 42, Color::Red);
                drawText("Press ENTER to play again", 155, 365, 22);
            }
            else if (state == State::Won)
            {
                drawText("YOU WIN!", 225, 300, 42, Color::Yellow);
                drawText("Press ENTER to play again", 155, 365, 22);
            }

            drawText("ESC: menu", 10, WINDOW_HEIGHT - 25, 14, Color(180, 180, 180));
        }

        window.display();
    }
};

int main()
{
    PacmanGame game;
    game.run();
    return 0;
}
