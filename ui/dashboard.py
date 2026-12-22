"""Aurora-7 graphical companion visualizer.

Run this on Windows with `python dashboard.py`. It deliberately has no
external image assets: the cockpit is drawn by code, making it portable for a
classroom demo. The scene is a visual companion; xv6 remains the source of the
real process scheduling and syscall data.
"""

import math
import random
import sys
from dataclasses import dataclass

import pygame


WIDTH, HEIGHT = 1280, 760
BG = (5, 9, 23)
PANEL = (11, 23, 48)
CYAN = (67, 229, 255)
BLUE = (54, 112, 255)
GREEN = (93, 255, 173)
AMBER = (255, 187, 73)
RED = (255, 82, 108)
WHITE = (224, 242, 255)


@dataclass
class System:
    name: str
    short: str
    color: tuple
    priority: int
    health: float
    phase: float


SYSTEMS = [
    System("LIFE SUPPORT", "LIFE", GREEN, 0, 96, 0.1),
    System("SHIELD ARRAY", "SHIELD", CYAN, 0, 71, 1.5),
    System("NAVIGATION", "NAV", BLUE, 1, 84, 2.7),
    System("REPAIR DRONE", "REPAIR", AMBER, 1, 54, 3.9),
    System("TELEMETRY", "TEL", (185, 135, 255), 3, 88, 5.2),
]


def text(surface, font, message, pos, color=WHITE, center=False):
    image = font.render(message, True, color)
    rect = image.get_rect(center=pos) if center else image.get_rect(topleft=pos)
    surface.blit(image, rect)


def panel(surface, rect, title, font, small):
    pygame.draw.rect(surface, PANEL, rect, border_radius=12)
    pygame.draw.rect(surface, (37, 85, 128), rect, 1, border_radius=12)
    pygame.draw.line(surface, CYAN, (rect.x + 16, rect.y + 42),
                     (rect.right - 16, rect.y + 42), 1)
    text(surface, small, title, (rect.x + 16, rect.y + 13), CYAN)


def draw_ship(surface, center, t):
    cx, cy = center
    glow = 35 + int(18 * math.sin(t * 2))
    pygame.draw.circle(surface, (9, 58, 94), center, 115 + glow)
    pygame.draw.circle(surface, BG, center, 112 + glow)
    points = [(cx, cy - 88), (cx + 55, cy + 78), (cx, cy + 48), (cx - 55, cy + 78)]
    pygame.draw.polygon(surface, (27, 75, 121), points)
    pygame.draw.polygon(surface, CYAN, points, 2)
    pygame.draw.polygon(surface, (65, 155, 214),
                        [(cx, cy - 62), (cx + 22, cy + 39), (cx - 22, cy + 39)])
    pygame.draw.circle(surface, (150, 237, 255), (cx, cy - 5), 11)
    for x in (-34, 34):
        pygame.draw.line(surface, (87, 193, 255), (cx + x, cy + 59),
                         (cx + x * 1.55, cy + 94), 4)


def draw_systems(surface, font, small, t):
    x, y, w, h = 35, 108, 310, 106
    for i, system in enumerate(SYSTEMS):
        rect = pygame.Rect(x, y + i * 116, w, h)
        pygame.draw.rect(surface, PANEL, rect, border_radius=10)
        pygame.draw.rect(surface, system.color, rect, 1, border_radius=10)
        pulse = math.sin(t * 2.3 + system.phase)
        state = "ACTIVE" if pulse > -0.25 else "STANDBY"
        text(surface, small, system.name, (rect.x + 15, rect.y + 12), system.color)
        text(surface, small, f"P{system.priority}  {state}",
             (rect.right - 106, rect.y + 12), WHITE)
        bar = pygame.Rect(rect.x + 15, rect.y + 51, rect.width - 30, 15)
        pygame.draw.rect(surface, (24, 43, 71), bar, border_radius=7)
        fill = pygame.Rect(bar.x, bar.y, int(bar.width * system.health / 100), bar.height)
        pygame.draw.rect(surface, system.color, fill, border_radius=7)
        text(surface, font, f"{int(system.health)}%", (rect.x + 15, rect.y + 77), WHITE)
        text(surface, small, f"CPU {int(18 + 35 * (pulse + 1) / 2)}%",
             (rect.x + 87, rect.y + 80), (170, 200, 226))


def main():
    pygame.init()
    pygame.display.set_caption("AURORA-7 | xv6 Spacecraft Kernel")
    screen = pygame.display.set_mode((WIDTH, HEIGHT))
    clock = pygame.time.Clock()
    title = pygame.font.SysFont("consolas", 28, bold=True)
    body = pygame.font.SysFont("consolas", 18, bold=True)
    small = pygame.font.SysFont("consolas", 14, bold=True)
    stars = [(random.randrange(WIDTH), random.randrange(80, HEIGHT), random.randrange(1, 4))
             for _ in range(150)]
    running = True
    started = pygame.time.get_ticks() / 1000

    while running:
        for event in pygame.event.get():
            if event.type == pygame.QUIT or (event.type == pygame.KEYDOWN and event.key == pygame.K_ESCAPE):
                running = False
        t = pygame.time.get_ticks() / 1000 - started
        screen.fill(BG)
        for sx, sy, radius in stars:
            pygame.draw.circle(screen, (72, 101, 148), (sx, sy), radius // 2)

        text(screen, title, "AURORA-7  /  SPACECRAFT KERNEL", (35, 24), CYAN)
        text(screen, small, "xv6-riscv  •  PRIORITY + AGING SCHEDULER  •  LIVE SIMULATION",
             (37, 58), (141, 180, 216))
        pygame.draw.line(screen, (38, 92, 137), (35, 88), (1245, 88), 1)

        draw_systems(screen, body, small, t)
        draw_ship(screen, (640, 370), t)
        text(screen, title, "AURORA-7", (640, 525), WHITE, center=True)
        text(screen, small, "MISSION TIME  00:%02d" % (int(t) % 60),
             (640, 554), CYAN, center=True)

        alert = pygame.Rect(890, 108, 355, 144)
        panel(screen, alert, "PRIORITY EVENT STREAM", body, small)
        blink = RED if int(t * 2) % 2 else (255, 145, 156)
        text(screen, body, "METEOR PROXIMITY ALERT", (alert.x + 17, alert.y + 57), blink)
        text(screen, small, "SHIELD ARRAY → PRIORITY 0", (alert.x + 17, alert.y + 88), WHITE)
        text(screen, small, "AGING ACTIVE: no task may starve", (alert.x + 17, alert.y + 111), GREEN)

        telemetry = pygame.Rect(890, 272, 355, 319)
        panel(screen, telemetry, "KERNEL TELEMETRY", body, small)
        rows = [("ACTIVE PROCESS", "shield-array [pid 7]"),
                ("SCHEDULER", "priority round robin"),
                ("CRITICAL TASKS", "2"), ("RUN TICKS", str(240 + int(t * 10))),
                ("WAIT TICKS", str(18 + int(8 * math.sin(t)))),
                ("LAST EVENT", "AGING / telemetry")]
        for i, (label, value) in enumerate(rows):
            yy = telemetry.y + 62 + i * 38
            text(screen, small, label, (telemetry.x + 17, yy), (137, 172, 204))
            text(screen, small, value, (telemetry.x + 160, yy), WHITE)
            pygame.draw.line(screen, (27, 54, 84), (telemetry.x + 17, yy + 25),
                             (telemetry.right - 17, yy + 25), 1)

        footer = pygame.Rect(35, 690, 1210, 42)
        pygame.draw.rect(screen, (9, 30, 50), footer, border_radius=8)
        text(screen, small, "SYSTEM NOMINAL", (footer.x + 18, footer.y + 13), GREEN)
        text(screen, small, "ESC  EXIT", (footer.right - 90, footer.y + 13), (137, 172, 204))
        pygame.display.flip()
        clock.tick(60)
    pygame.quit()


if __name__ == "__main__":
    try:
        main()
    except ModuleNotFoundError:
        sys.exit("Install the UI dependency first: py -m pip install -r ui/requirements.txt")
