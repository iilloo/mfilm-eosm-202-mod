// The five Sony bodies M-Film Sony runs on, from the back: HNGSeries' photos (assets/img/sony-backs/<id>.webp,
// 2720 x 1530 originals with the LCD cut out), and where each of the buttons M-Film uses sits on them,
// in the photo's pixels. screen: the LCD (16:9). wheel: the control wheel, its centre button and ring.
// Buttons M-Film doesn't use (Fn, AEL, C1-C3, the mode dial) are left as the photo shows them.

const B = (id, model, name, screen, wheel, keys, shutter = null) => ({ id, model, name, view: [2720, 1530], screen, wheel, keys, shutter });

export const SONY_BODIES = [
  B('a5000', 'ILCE-5000', 'Sony a5000', [375, 531, 1749, 1305], { x: 2203, y: 912, r: 180, c: 80 },
    [['MENU', 2057, 600, 66], ['PLAY', 2057, 1245, 66], ['TRASH', 2303, 1245, 66], ['MOVIE', 2290, 277, 52]], [2045, 172, 270, 70]),
  B('a5100', 'ILCE-5100', 'Sony a5100', [261, 495, 1785, 1373], { x: 2296, y: 946, r: 195, c: 97 },
    [['MENU', 2134, 577, 70], ['PLAY', 2134, 1308, 70], ['TRASH', 2412, 1308, 70], ['MOVIE', 2389, 206, 55]], [2117, 97, 300, 70]),
  B('a6000', 'ILCE-6000', 'Sony a6000', [472, 626, 1577, 1251], { x: 1989, y: 946, r: 146, c: 70 },
    [['MENU', 1605, 465, 80, 160], ['PLAY', 1870, 1205, 62], ['TRASH', 2073, 1205, 62], ['MOVIE', 2296, 473, 40]]),
  B('a6300', 'ILCE-6300', 'Sony a6300', [346, 591, 1650, 1334], { x: 2124, y: 974, r: 170, c: 83 },
    [['MENU', 1621, 397, 80, 160], ['PLAY', 1985, 1273, 65], ['TRASH', 2222, 1273, 65], ['MOVIE', 2465, 417, 40]]),
  B('a6500', 'ILCE-6500', 'Sony a6500', [366, 586, 1648, 1322], { x: 2115, y: 963, r: 167, c: 81 },
    [['MENU', 1619, 390, 80, 160], ['PLAY', 1985, 1266, 65], ['TRASH', 2218, 1266, 65], ['MOVIE', 2463, 410, 40]]),
];

/** The body for a model id from config.js (ILCE-5000 ...), the a5000 if it is not one of these. */
export const sonyBody = (model) => SONY_BODIES.find((b) => b.model === model) || SONY_BODIES[0];
