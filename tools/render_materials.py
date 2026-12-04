"""Параметрические материалы X32 Rack. Запуск из любой папки: Python, NumPy и Pillow."""
from pathlib import Path

import numpy as np
from PIL import Image

SCALE = 4
SIZE = 96 * SCALE
axis = (np.arange(SIZE) + 0.5) / SCALE - 48
x, y = np.meshgrid(axis, axis)
radius = np.hypot(x, y)
angle = np.arctan2(y, x)
noise = np.random.default_rng(32).normal(0, 1, radius.shape)


def mask(distance):
    """Покрытие пикселя по расстоянию до границы, внутри знак отрицательный."""
    return np.clip(0.5 - distance * SCALE, 0, 1)


def gauss(distance, width):
    return np.exp(-0.5 * (distance / width) ** 2)


def color(value):
    return np.repeat(value[..., None], 3, axis=2)


def capsule(xp, yp, half_length, r):
    return np.hypot(np.maximum(abs(xp) - half_length, 0), yp) - r


class Surface:
    def __init__(self):
        self.rgb = np.zeros((*x.shape, 3))
        self.alpha = np.zeros(x.shape)

    def coat(self, shade, coverage):
        opacity = np.clip(coverage, 0, 1)
        self.rgb = self.rgb * (1 - opacity[..., None]) + shade * opacity[..., None]
        self.alpha = self.alpha * (1 - opacity) + opacity

    def image(self):
        straight = self.rgb / np.maximum(self.alpha[..., None], 1e-8)
        return Image.fromarray(np.uint8(np.clip(np.dstack((straight, self.alpha * 255)), 0, 255)))


def level_ring(lit):
    surface = Surface()
    surface.coat(np.array([5, 5, 6]), 0.45 * gauss(np.maximum(np.hypot(x-1, y-2)-40, 0), 2))
    bevel = gauss(radius-41.2, 0.55) * (-0.45*x-0.8*y) / 42
    bezel = 38 - 0.16*y + 19*bevel + noise*1.6
    surface.coat(color(bezel) + [2, 1, 0], mask(radius-42))
    for i in range(13):
        a = np.deg2rad(135 + i * 22.5)
        along = x * np.cos(a) + y * np.sin(a)
        across = -x * np.sin(a) + y * np.cos(a)
        d = capsule(along - 35.5, across, 3.35, 1.55)
        surface.coat(color(48 + noise), mask(d - .55))
        surface.coat(color(15 + noise), mask(d - .18))
        if i >= lit:
            surface.coat(color(31 + noise + 2 * across), mask(d + .18))
        else:
            surface.coat(np.array([252, 76, 26]), .23 * gauss(np.maximum(d, 0), 1.25))
            lens = gauss(across, 1.2) * gauss(along - 36.3, 5)
            surface.coat(np.array([232, 73, 36]) + lens[..., None] * [22, 56, 38], mask(d))
    return surface.image()


def rotary(phase):
    surface = Surface()
    surface.coat(np.array([4, 4, 5]), 0.78 * gauss(np.maximum(np.hypot(x-1.6, y-2.7)-21, 0), 2.4))

    # Радиус меняется вдоль восьми неглубоких выемок литого колпачка.
    flute = (0.5 + 0.5 * np.cos(8 * (angle - phase + 0.15))) ** 3
    edge = 23.5 - 1.15 * flute
    top = np.hypot(x, y + 0.9)
    slope = np.clip((edge - radius) / 8.5, 0, 1)
    height = 12 * np.sin(slope * np.pi / 2)
    zy, zx = np.gradient(height, 1 / SCALE)
    norm = np.sqrt(1 + zx*zx + zy*zy)
    nx, ny, nz = -zx / norm, -zy / norm, 1 / norm
    diffuse = np.maximum(0, -.40*nx - .76*ny + .50*nz)
    rx, ry = 2*nx*nz, 2*ny*nz
    softbox = gauss(rx + .45, .34) * gauss(ry + .72, .22)
    rim_light = gauss(rx - .83, .14) * gauss(ry + .28, .34)
    side = 13 + 36*diffuse + 58*softbox + 24*rim_light - 6*flute + noise
    surface.coat(color(side), mask(radius - edge))
    # Мелкое зерно на плоском торце и узкая фаска вокруг него.
    cap = 32 + 22*gauss(x + 5, 15)*gauss(y + 15, 11) - .30*y + 2.8*noise
    lip = gauss(top - 14.9, .65) * (-.35*x - .85*y) / 15
    surface.coat(color(cap + 15*lip), mask(top - 15.4))
    return surface.image()


def main():
    atlas = Image.new("RGBA", (4*SIZE, 8*SIZE))
    for i in range(14):
        atlas.paste(level_ring(i), ((i%4)*SIZE, (i//4)*SIZE))
    # Восемь выемок дают период 45°. Источник света остаётся на месте.
    for frame in range(16):
        atlas.paste(rotary(np.deg2rad(frame * 45 / 16)), ((frame%4)*SIZE, (4+frame//4)*SIZE))
    # Бесшовное полупрозрачное зерно для порошкового покрытия и штампованной стали.
    grain = np.zeros((SIZE,SIZE,4),dtype=np.uint8)
    grain[:,:,:3] = np.where(noise[...,None]>0,255,0)
    grain[:,:,3] = np.clip(abs(noise)*4,0,14)
    atlas.paste(Image.fromarray(grain),(3*SIZE,3*SIZE))
    dest = Path(__file__).resolve().parents[1] / "src/resources/rack/rack-materials.png"
    atlas.save(dest, optimize=True)


if __name__ == "__main__":
    main()
