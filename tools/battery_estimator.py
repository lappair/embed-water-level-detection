"""
Low-Power ESP32 Water Tank Node — Battery Life Estimator (2000 mAh).

Calculates time-weighted average current across Active, Light-Sleep, and Deep-Sleep
phases and compares Always-Active vs Deep-Sleep-Only vs Deep+Light-Sleep.
"""

from __future__ import annotations

import argparse
import csv
import math
from dataclasses import dataclass
from pathlib import Path


@dataclass(frozen=True)
class PhaseProfile:
    name: str
    i_active_ma: float
    t_active_ms: float
    i_light_ma: float
    t_light_ms: float
    i_deep_ma: float
    t_deep_ms: float
    i_wifi_ma: float = 0.0
    t_wifi_ms: float = 0.0


def compute_cycle_metrics(
    profile: PhaseProfile,
    capacity_mah: float = 2000.0,
    derating: float = 0.80,
) -> dict[str, float]:
    total_ms = (
        profile.t_active_ms + profile.t_light_ms + profile.t_wifi_ms + profile.t_deep_ms
    )
    if total_ms <= 0:
        raise ValueError("Total cycle duration must be > 0 ms")
    if any(
        v < 0
        for v in (
            profile.i_active_ma,
            profile.t_active_ms,
            profile.i_light_ma,
            profile.t_light_ms,
            profile.i_wifi_ma,
            profile.t_wifi_ms,
            profile.i_deep_ma,
            profile.t_deep_ms,
        )
    ):
        raise ValueError("Current and duration values must be non-negative")

    active_charge_ma_ms = profile.i_active_ma * profile.t_active_ms
    light_charge_ma_ms = profile.i_light_ma * profile.t_light_ms
    wifi_charge_ma_ms = profile.i_wifi_ma * profile.t_wifi_ms
    deep_charge_ma_ms = profile.i_deep_ma * profile.t_deep_ms
    total_charge_ma_ms = (
        active_charge_ma_ms + light_charge_ma_ms + wifi_charge_ma_ms + deep_charge_ma_ms
    )

    i_avg_ma = total_charge_ma_ms / total_ms
    if i_avg_ma <= 0:
        raise ValueError("Average current must be > 0 mA")

    hours_ideal = capacity_mah / i_avg_ma
    hours_realistic = (capacity_mah * derating) / i_avg_ma

    return {
        "total_s": total_ms / 1000.0,
        "i_avg_ma": i_avg_ma,
        "charge_per_cycle_uah": (total_charge_ma_ms / 3_600_000.0) * 1000.0,
        "active_share_pct": (active_charge_ma_ms / total_charge_ma_ms) * 100.0,
        "light_share_pct": (light_charge_ma_ms / total_charge_ma_ms) * 100.0,
        "wifi_share_pct": (wifi_charge_ma_ms / total_charge_ma_ms) * 100.0,
        "deep_share_pct": (deep_charge_ma_ms / total_charge_ma_ms) * 100.0,
        "hours_ideal": hours_ideal,
        "days_ideal": hours_ideal / 24.0,
        "hours_realistic": hours_realistic,
        "days_realistic": hours_realistic / 24.0,
    }


def compare_strategies(
    profile: PhaseProfile,
    capacity_mah: float = 2000.0,
    derating: float = 0.80,
) -> list[tuple[str, dict[str, float]]]:
    total_ms = (
        profile.t_active_ms + profile.t_light_ms + profile.t_wifi_ms + profile.t_deep_ms
    )

    always_active = PhaseProfile(
        name="1. Tanpa Sleep (Always Active)",
        i_active_ma=profile.i_active_ma,
        t_active_ms=total_ms - profile.t_wifi_ms,
        i_light_ma=0.0,
        t_light_ms=0.0,
        i_deep_ma=0.0,
        t_deep_ms=0.0,
        i_wifi_ma=profile.i_wifi_ma,
        t_wifi_ms=profile.t_wifi_ms,
    )
    deep_only = PhaseProfile(
        name="2. Deep-Sleep Saja (delay 60 ms antar-ping)",
        i_active_ma=profile.i_active_ma,
        t_active_ms=profile.t_active_ms + profile.t_light_ms,
        i_light_ma=0.0,
        t_light_ms=0.0,
        i_deep_ma=profile.i_deep_ma,
        t_deep_ms=profile.t_deep_ms,
        i_wifi_ma=profile.i_wifi_ma,
        t_wifi_ms=profile.t_wifi_ms,
    )
    deep_and_light = PhaseProfile(
        name="3. Deep-Sleep + Light-Sleep (Implementasi)",
        i_active_ma=profile.i_active_ma,
        t_active_ms=profile.t_active_ms,
        i_light_ma=profile.i_light_ma,
        t_light_ms=profile.t_light_ms,
        i_deep_ma=profile.i_deep_ma,
        t_deep_ms=profile.t_deep_ms,
        i_wifi_ma=profile.i_wifi_ma,
        t_wifi_ms=profile.t_wifi_ms,
    )

    return [
        (p.name, compute_cycle_metrics(p, capacity_mah=capacity_mah, derating=derating))
        for p in (always_active, deep_only, deep_and_light)
    ]


def print_report(profile: PhaseProfile, capacity_mah: float, derating: float) -> None:
    print(f"\n=== Profil: {profile.name} (Baterai {capacity_mah:.0f} mAh, derating {derating*100:.0f}%) ===")
    wifi_str = (
        f" | I_wifi={profile.i_wifi_ma:.3f} mA ({profile.t_wifi_ms:.1f} ms)"
        if profile.t_wifi_ms > 0
        else ""
    )
    print(
        f"Input: I_ping={profile.i_active_ma:.3f} mA ({profile.t_active_ms:.1f} ms) | "
        f"I_light={profile.i_light_ma:.3f} mA ({profile.t_light_ms:.1f} ms){wifi_str} | "
        f"I_deep={profile.i_deep_ma:.4f} mA ({profile.t_deep_ms:.1f} ms)"
    )

    rows = compare_strategies(profile, capacity_mah=capacity_mah, derating=derating)
    header = (
        f"{'Skenario':<45} | {'I_avg (mA)':>10} | {'Ideal (jam/hari)':>18} | "
        f"{'Realistis 80%':>16}"
    )
    print("-" * len(header))
    print(header)
    print("-" * len(header))
    for label, m in rows:
        ideal_str = f"{m['hours_ideal']:.1f} j / {m['days_ideal']:.1f} h"
        real_str = f"{m['hours_realistic']:.1f} j / {m['days_realistic']:.1f} h"
        print(f"{label:<45} | {m['i_avg_ma']:>10.4f} | {ideal_str:>18} | {real_str:>16}")

    impl = rows[2][1]
    deep_only = rows[1][1]
    awake_saving_pct = (
        ((deep_only["i_avg_ma"] - impl["i_avg_ma"]) / deep_only["i_avg_ma"]) * 100.0
    )
    print(
        f"Porsi energi (Deep+Light): Ping={impl['active_share_pct']:.2f}% | "
        f"Light={impl['light_share_pct']:.2f}% | WiFi={impl['wifi_share_pct']:.2f}% | "
        f"Deep={impl['deep_share_pct']:.2f}% | Penghematan Light-Sleep vs delay(): {awake_saving_pct:.2f}%"
    )


def load_csv_profiles(path: Path) -> list[PhaseProfile]:
    profiles: list[PhaseProfile] = []
    with path.open(newline="", encoding="utf-8") as f:
        for row in csv.DictReader(f):
            if not row.get("scenario") or row["scenario"].strip().startswith("#"):
                continue
            profiles.append(
                PhaseProfile(
                    name=row["scenario"].strip(),
                    i_active_ma=float(row["i_active_ma"]),
                    t_active_ms=float(row["t_active_ms"]),
                    i_light_ma=float(row["i_light_ma"]),
                    t_light_ms=float(row["t_light_ms"]),
                    i_deep_ma=float(row["i_deep_ma"]),
                    t_deep_ms=float(row["t_deep_ms"]),
                    i_wifi_ma=float(row.get("i_wifi_ma") or 0.0),
                    t_wifi_ms=float(row.get("t_wifi_ms") or 0.0),
                )
            )
    return profiles


def run_self_test() -> None:
    p = PhaseProfile(
        name="unit_test",
        i_active_ma=50.0,
        t_active_ms=40.0,
        i_light_ma=2.0,
        t_light_ms=240.0,
        i_wifi_ma=100.0,
        t_wifi_ms=2000.0,
        i_deep_ma=0.02,
        t_deep_ms=120_000.0,
    )
    m = compute_cycle_metrics(p, capacity_mah=2000.0, derating=0.80)
    expected_i_avg = (50.0 * 40.0 + 2.0 * 240.0 + 100.0 * 2000.0 + 0.02 * 120_000.0) / 122_280.0
    assert math.isclose(m["i_avg_ma"], expected_i_avg, rel_tol=1e-9)
    assert math.isclose(m["hours_ideal"], 2000.0 / expected_i_avg, rel_tol=1e-9)
    assert math.isclose(m["hours_realistic"], 1600.0 / expected_i_avg, rel_tol=1e-9)
    assert math.isclose(
        m["active_share_pct"] + m["light_share_pct"] + m["wifi_share_pct"] + m["deep_share_pct"],
        100.0,
        rel_tol=1e-9,
    )

    comp = compare_strategies(p, capacity_mah=2000.0)
    assert comp[0][1]["i_avg_ma"] > comp[1][1]["i_avg_ma"] > comp[2][1]["i_avg_ma"]
    print("Self-test passed.")


def main() -> None:
    parser = argparse.ArgumentParser(
        description="Hitung arus rata-rata & estimasi umur baterai 2000 mAh (ESP32 Water Tank Node)."
    )
    parser.add_argument("--csv", type=Path, help="File CSV berisi data pengukuran arus.")
    parser.add_argument("--capacity", type=float, default=2000.0, help="Kapasitas baterai (mAh).")
    parser.add_argument("--derating", type=float, default=0.80, help="Efisiensi baterai realistis (0-1).")
    parser.add_argument("--i-active", type=float, help="Arus fase active/ping (mA).")
    parser.add_argument("--t-active", type=float, default=40.0, help="Durasi fase active/ping (ms).")
    parser.add_argument("--i-light", type=float, help="Arus fase light-sleep (mA).")
    parser.add_argument("--t-light", type=float, default=240.0, help="Durasi fase light-sleep (ms).")
    parser.add_argument("--i-wifi", type=float, default=0.0, help="Arus fase kirim Wi-Fi (mA).")
    parser.add_argument("--t-wifi", type=float, default=0.0, help="Durasi fase kirim Wi-Fi (ms).")
    parser.add_argument("--i-deep", type=float, help="Arus fase deep-sleep (mA).")
    parser.add_argument("--t-deep", type=float, default=120000.0, help="Durasi fase deep-sleep (ms).")
    parser.add_argument("--self-test", action="store_true", help="Jalankan verifikasi rumus.")
    args = parser.parse_args()

    if args.self_test:
        run_self_test()
        return

    if args.i_active is not None and args.i_light is not None and args.i_deep is not None:
        profile = PhaseProfile(
            name="Pengukuran Manual",
            i_active_ma=args.i_active,
            t_active_ms=args.t_active,
            i_light_ma=args.i_light,
            t_light_ms=args.t_light,
            i_wifi_ma=args.i_wifi,
            t_wifi_ms=args.t_wifi,
            i_deep_ma=args.i_deep,
            t_deep_ms=args.t_deep,
        )
        print_report(profile, args.capacity, args.derating)
        return

    csv_path = args.csv or (Path(__file__).resolve().parent.parent / "data" / "power_measurements.csv")
    for profile in load_csv_profiles(csv_path):
        print_report(profile, args.capacity, args.derating)


if __name__ == "__main__":
    main()
