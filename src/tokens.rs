//! Portable PRISM Fluid design tokens and spring motion parameters.
//! Zero OS or toolkit dependencies — shared source of truth across GTK,
//! Compose, and future Windows/macOS/iOS adapters.

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct ThemeTokens {
    pub id: u8,
    pub name: &'static str,
    pub light: bool,
    pub background: u32,
    pub surface: u32,
    pub on_surface: u32,
    pub accent: u32,
}

/// All 8 PRISM Fluid themes matching `apps/android/.../Glass.kt` and `ui/style.h`.
pub const THEMES: [ThemeTokens; 8] = [
    ThemeTokens {
        id: 0,
        name: "Burgundy Noir",
        light: false,
        background: 0x190f16,
        surface: 0x34202b,
        on_surface: 0xf4ebe8,
        accent: 0xf2ac9f,
    },
    ThemeTokens {
        id: 1,
        name: "Amethyst Smoke",
        light: false,
        background: 0x171421,
        surface: 0x322b43,
        on_surface: 0xf1eafa,
        accent: 0xc8aff6,
    },
    ThemeTokens {
        id: 2,
        name: "Espresso Glass",
        light: false,
        background: 0x1d1410,
        surface: 0x3b2b23,
        on_surface: 0xfaefdf,
        accent: 0xefba84,
    },
    ThemeTokens {
        id: 3,
        name: "Graphite Frost",
        light: false,
        background: 0x16171a,
        surface: 0x2c3035,
        on_surface: 0xf0f2f5,
        accent: 0xc8d2de,
    },
    ThemeTokens {
        id: 4,
        name: "Obsidian",
        light: false,
        background: 0x060607,
        surface: 0x101012,
        on_surface: 0xfafafa,
        accent: 0xe4e4ed,
    },
    ThemeTokens {
        id: 5,
        name: "Ivory Mist",
        light: true,
        background: 0xfbf7f1,
        surface: 0xf4e8dc,
        on_surface: 0x39222a,
        accent: 0x933b54,
    },
    ThemeTokens {
        id: 6,
        name: "Lavender Pearl",
        light: true,
        background: 0xf8f7fc,
        surface: 0xebe8f4,
        on_surface: 0x302945,
        accent: 0x675394,
    },
    ThemeTokens {
        id: 7,
        name: "Moss & Stone",
        light: false,
        background: 0x171c18,
        surface: 0x2c352c,
        on_surface: 0xf0efdf,
        accent: 0xc8d5a3,
    },
];

pub fn theme(id: u8) -> &'static ThemeTokens {
    THEMES.get(id as usize).unwrap_or(&THEMES[0])
}

/// Critically/under-damped spring state for interruptible elastic navigation.
#[derive(Clone, Copy, Debug)]
pub struct SpringState {
    pub value: f64,
    pub velocity: f64,
    pub target: f64,
}

impl SpringState {
    pub const fn new(value: f64) -> Self {
        Self {
            value,
            velocity: 0.0,
            target: value,
        }
    }

    pub fn retarget(&mut self, target: f64, reduced_motion: bool) {
        self.target = target;
        if reduced_motion {
            self.value = target;
            self.velocity = 0.0;
        }
    }

    /// Semi-implicit Euler step clamped to prevent instability on frame drops.
    pub fn step(&mut self, dt_seconds: f64, damping_ratio: f64, stiffness: f64) -> f64 {
        let dt = dt_seconds.clamp(0.0, 0.05);
        if dt == 0.0 {
            return self.value;
        }
        let omega = stiffness.max(1.0).sqrt();
        let damping = 2.0 * damping_ratio.clamp(0.1, 2.0) * omega;
        let accel = stiffness * (self.target - self.value) - damping * self.velocity;
        self.velocity += accel * dt;
        self.value += self.velocity * dt;
        if (self.target - self.value).abs() < 1e-4 && self.velocity.abs() < 1e-3 {
            self.value = self.target;
            self.velocity = 0.0;
        }
        self.value
    }

    pub fn settled(&self) -> bool {
        (self.target - self.value).abs() < 1e-4 && self.velocity.abs() < 1e-3
    }
}

/// Elastic pill edge stiffnesses matching Pocket (`Pocket.kt`) and desktop (`ui/tab_motion.h`).
pub const NAV_DAMPING: f64 = 0.84;
pub const NAV_LEAD_STIFFNESS: f64 = 650.0;
pub const NAV_TRAIL_STIFFNESS: f64 = 235.0;

#[derive(Clone, Copy, Debug)]
pub struct ElasticPill {
    pub left: SpringState,
    pub right: SpringState,
}

impl ElasticPill {
    pub const fn new(index: usize) -> Self {
        let i = index as f64;
        Self {
            left: SpringState::new(i),
            right: SpringState::new(i + 1.0),
        }
    }

    pub fn select(&mut self, index: usize, reduced_motion: bool) {
        let t = index as f64;
        self.left.retarget(t, reduced_motion);
        self.right.retarget(t + 1.0, reduced_motion);
    }

    pub fn step(&mut self, dt_seconds: f64) -> (f64, f64) {
        let moving_left = self.left.target < self.left.value;
        let (kl, kr) = if moving_left {
            (NAV_LEAD_STIFFNESS, NAV_TRAIL_STIFFNESS)
        } else {
            (NAV_TRAIL_STIFFNESS, NAV_LEAD_STIFFNESS)
        };
        let l = self.left.step(dt_seconds, NAV_DAMPING, kl);
        let r = self.right.step(dt_seconds, NAV_DAMPING, kr).max(l + 0.85);
        (l, r)
    }

    pub fn settled(&self) -> bool {
        self.left.settled() && self.right.settled()
    }
}

/// Portable spacing, radius and typography scale.
pub mod scale {
    pub const RADIUS_CARD: f32 = 24.0;
    pub const RADIUS_PILL: f32 = 26.0;
    pub const RADIUS_CHIP: f32 = 16.0;
    pub const SPACE_XS: f32 = 4.0;
    pub const SPACE_SM: f32 = 8.0;
    pub const SPACE_MD: f32 = 12.0;
    pub const SPACE_LG: f32 = 16.0;
    pub const SPACE_XL: f32 = 24.0;
    pub const MIN_TOUCH_TARGET: f32 = 48.0;
}

/// Relative luminance contrast ratio check (WCAG 2.1).
pub fn contrast_ratio(fg: u32, bg: u32) -> f64 {
    fn lin(c: u32) -> f64 {
        let s = (c & 255) as f64 / 255.0;
        if s <= 0.03928 {
            s / 12.92
        } else {
            ((s + 0.055) / 1.055).powf(2.4)
        }
    }
    fn lum(hex: u32) -> f64 {
        0.2126 * lin(hex >> 16) + 0.7152 * lin(hex >> 8) + 0.0722 * lin(hex)
    }
    let (l1, l2) = (lum(fg), lum(bg));
    let (hi, lo) = if l1 > l2 { (l1, l2) } else { (l2, l1) };
    (hi + 0.05) / (lo + 0.05)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn all_themes_meet_wcag_aa_body_contrast() {
        for t in THEMES {
            let body = contrast_ratio(t.on_surface, t.surface);
            let accent = contrast_ratio(t.accent, t.background);
            assert!(body >= 4.5, "{} body contrast {body:.2} < 4.5", t.name);
            assert!(
                accent >= 4.5,
                "{} accent contrast {accent:.2} < 4.5",
                t.name
            );
        }
    }

    #[test]
    fn elastic_pill_leads_and_settles() {
        let mut pill = ElasticPill::new(0);
        pill.select(3, false);
        let (l, r) = pill.step(0.016);
        assert!(
            r - l > 1.0,
            "right edge should stretch ahead when moving right"
        );
        for _ in 0..200 {
            pill.step(0.016);
        }
        assert!(pill.settled());
        assert!((pill.left.value - 3.0).abs() < 1e-3);
        assert!((pill.right.value - 4.0).abs() < 1e-3);

        pill.select(1, true);
        assert!(pill.settled());
        assert_eq!(pill.left.value, 1.0);
    }
}
