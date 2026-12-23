// Copyright TSAV. All Rights Reserved.
#pragma once

// See Docs/NovaStar.md for source documents and profile assumptions. Ports
// count independent LED chains, never control, loop, backup or mirrored I/O.
namespace TSAVNovaStar
{
    enum class EOutput : uint8
    {
        Copper,             // 1G Ethernet only
        Copy8, Copy10,      // Ethernet + mirrored OPT (8 or 10 chains per OPT)
        Fiber8, Fiber10,    // OPT only, 1G fan-out
        Copper5, Copy40,    // 5G Ethernet, without or with a 40G mirror
        Fiber40, FourOpt5   // 5G fan-out through one QSFP+ or four SFP+ links
    };

    struct FProcessor
    {
        const TCHAR* Model;
        int32 Ports;
        int64 TotalPixels;
        int32 PixelsPerPort;
        const TCHAR* Notes;
        EOutput Output = EOutput::Copper;
        int32 PortsPerCard = Ports;
        int64 PixelsPerCard = TotalPixels;
        int32 PortGbps = Output == EOutput::Copper5 || Output == EOutput::Copy40 ||
                         Output == EOutput::Fiber40 || Output == EOutput::FourOpt5 ? 5 : 1;
    };

    enum class EConverter : uint8 { CVT10, CVT4K, Single, CVT8, CVTX1, CVTX5 };

    struct FExtender
    {
        const TCHAR* Model;
        int32 Ports;
        const TCHAR* Notes;
        EConverter Type;
        int32 Links = 1;
    };

    inline constexpr FExtender Extenders[] =
    {
        {TEXT("CVT10-S"), 10, TEXT("Single-mode LC. 8 or 10 outputs per OPT."), EConverter::CVT10},
        {TEXT("CVT10-M"), 10, TEXT("Multimode LC. 8 or 10 outputs per OPT."), EConverter::CVT10},
        {TEXT("CVT10 Pro-S"), 10, TEXT("Single-mode touring converter. 8 or 10 outputs per OPT."), EConverter::CVT10},
        {TEXT("CVT10 Pro-M"), 10, TEXT("Multimode touring converter. 8 or 10 outputs per OPT."), EConverter::CVT10},
        {TEXT("CVT4K-S"), 16, TEXT("Single-mode. OPT 1 feeds 1-8, OPT 2 feeds 9-16."), EConverter::CVT4K, 2},
        {TEXT("CVT4K-M"), 16, TEXT("Multimode. OPT 1 feeds 1-8, OPT 2 feeds 9-16."), EConverter::CVT4K, 2},
        {TEXT("CVT310"), 1, TEXT("One matched pair per chain. Multimode duplex LC, 850 nm."), EConverter::Single},
        {TEXT("CVT320"), 1, TEXT("One matched pair per chain. Single-mode duplex LC, 1310 nm."), EConverter::Single},
        {TEXT("CVT8-5GS"), 8, TEXT("40G single-mode to 5G. Use Cat6A S/FTP."), EConverter::CVT8},
        {TEXT("CVT8-5GM"), 8, TEXT("40G multimode MPO to 5G. Use Cat6A S/FTP."), EConverter::CVT8},
        {TEXT("CVTX"), 10, TEXT("1G mode. One 10G OPT link."), EConverter::CVTX1},
        {TEXT("CVTX Pro"), 10, TEXT("1G mode. One 10G OPT link."), EConverter::CVTX1},
        {TEXT("CVTX (5G)"), 8, TEXT("5G mode. Four active 10G OPT links. Use Cat6A S/FTP."), EConverter::CVTX5, 4},
        {TEXT("CVTX Pro (5G)"), 8, TEXT("5G mode. Four active 10G OPT links. Use Cat6A S/FTP."), EConverter::CVTX5, 4}
    };

    // Modular presets are homogeneously populated. A card's pixel budget can
    // bind before its last port, especially with COEX chassis.
    inline constexpr FProcessor MX(const TCHAR* Model, int32 Cards, EOutput Output)
    {
        const int32 Count = Output == EOutput::Fiber10 ? 40 : 8;
        const int32 Limit = Output == EOutput::Fiber10 ? 659722 :
                            Output == EOutput::FourOpt5 ? 2950000 : 2951200;
        const TCHAR* Notes = Output == EOutput::Fiber10 ? TEXT("4x10G cards with CVT10 receivers. 40 chains per card.") :
                             Output == EOutput::FourOpt5 ? TEXT("4x10G cards with CVTX in 5G mode. Cat6A S/FTP.") :
                             Output == EOutput::Fiber40 ? TEXT("1x40G cards with CVT8-5G receivers. Cat6A S/FTP.") :
                                                          TEXT("8x5G Base-T cards. Direct Cat6A S/FTP.");
        return {Model, Count * Cards, 17694720LL * Cards, Limit, Notes, Output, Count, 17694720};
    }

    inline constexpr FProcessor HSeries(const TCHAR* Model, int32 Cards, EOutput Output)
    {
        const int32 Count = Output == EOutput::Copper ? 20 : Output == EOutput::Copy8 ? 16 :
                            Output == EOutput::Fiber8 ? 32 : 40;
        const TCHAR* Notes = Output == EOutput::Copper ? TEXT("Full chassis of 20xRJ45 cards.") :
                             Output == EOutput::Copy8 ? TEXT("16xRJ45 + 2xOPT cards. OPT mirrors Ethernet.") :
                             Output == EOutput::Fiber8 ? TEXT("4xOPT cards. 8 chains per independent OPT.") :
                                                         TEXT("Enhanced 4xOPT cards. 10 chains per independent OPT.");
        return {Model, Count * Cards, 650000LL * Count * Cards, 650000, Notes, Output, Count, 650000LL * Count};
    }

    // H model names alone denote the standard 20xRJ45 build. The suffix
    // identifies other card sets, not additional, simultaneous capacity.
    inline constexpr FProcessor Processors[] =
    {
        {TEXT("VX1000 Pro"), 10, 6500000, 650000, TEXT("10 Ethernet outputs or 1 active optical group."), EOutput::Copy10},
        {TEXT("VX400 Pro"), 4, 2600000, 650000, TEXT("4 independent outputs."), EOutput::Copy10},
        {TEXT("VX600 Pro"), 6, 3900000, 650000, TEXT("6 independent outputs."), EOutput::Copy10},
        {TEXT("VX2000 Pro"), 20, 13000000, 650000, TEXT("Two optical groups of 10. Backups add no capacity."), EOutput::Copy10},
        {TEXT("NovaPro UHD Jr"), 16, 10400000, 650000, TEXT("Video controller mode. Set OPT 3/4 to Copy."), EOutput::Copy8},
        {TEXT("MX40 Pro"), 20, 9000000, 659722, TEXT("COEX 1G. 20-port mode. OPT 3/4 mirror OPT 1/2."), EOutput::Copy10},
        {TEXT("MX40 Pro (40-port)"), 40, 9000000, 659722, TEXT("COEX 1G. Enable 40-port mode and use four OPT outputs."), EOutput::Fiber10},
        {TEXT("MX40 Pro (5G)"), 8, 9000000, 2950000, TEXT("Four OPT links to one CVTX in 5G mode."), EOutput::FourOpt5},
        {TEXT("MX30"), 10, 6500000, 659722, TEXT("COEX 1G. OPT 2 is a copy."), EOutput::Copy10},
        {TEXT("MX20"), 6, 3900000, 659722, TEXT("COEX 1G. 4096 px maximum per axis."), EOutput::Copy10},
        {TEXT("KU20"), 6, 3900000, 659722, TEXT("COEX 1G. 4096 px maximum per axis."), EOutput::Copy10},
        {TEXT("CX40 Pro"), 6, 9000000, 2951200, TEXT("COEX 5G. Six active outputs with or without CVT8-5G."), EOutput::Copy40},
        MX(TEXT("MX2000 Pro"), 2, EOutput::Fiber10),
        MX(TEXT("MX6000 Pro"), 8, EOutput::Fiber10),
        MX(TEXT("MX2000 Pro (40G)"), 2, EOutput::Fiber40),
        MX(TEXT("MX6000 Pro (40G)"), 8, EOutput::Fiber40),
        MX(TEXT("MX2000 Pro (CVTX 5G)"), 2, EOutput::FourOpt5),
        MX(TEXT("MX6000 Pro (CVTX 5G)"), 8, EOutput::FourOpt5),
        MX(TEXT("MX2000 Pro (5G Base-T)"), 2, EOutput::Copper5),
        MX(TEXT("MX6000 Pro (5G Base-T)"), 8, EOutput::Copper5),

        {TEXT("MCTRL4K"), 16, 8800000, 650000, TEXT("DP/HDMI input. OPT 1 and 2 cover 8 outputs each."), EOutput::Copy8},
        {TEXT("MCTRL R5"), 8, 4147200, 650000, TEXT("3840 x 1080 input. OPT 2 is backup."), EOutput::Copy8},
        {TEXT("MCTRL700 Pro"), 6, 2304000, 650000, TEXT("1920 x 1200 input.")},
        {TEXT("MCTRL700"), 6, 2304000, 650000, TEXT("1920 x 1200 input.")},
        {TEXT("MCTRL660 Pro"), 6, 2304000, 650000, TEXT("1920 x 1200 input. OPT 2 is backup."), EOutput::Copy8},
        {TEXT("MCTRL660"), 4, 2304000, 650000, TEXT("1920 x 1200 input.")},
        {TEXT("MCTRL600"), 4, 2304000, 650000, TEXT("1920 x 1200 input.")},
        {TEXT("MCTRL510"), 4, 2304000, 650000, TEXT("1920 x 1200 DVI. Uses RJ45 output with matched converters.")},
        {TEXT("MCTRL500"), 4, 2304000, 650000, TEXT("1920 x 1200 input.")},
        {TEXT("MCTRL300"), 2, 1300000, 650000, TEXT("Two independent 1G ports.")},
        {TEXT("FTSC4000"), 16, 8294400, 650000, TEXT("Floor controller. 3840 x 2160 DP. Verify optical mode on site.")},
        {TEXT("MSD600"), 4, 2304000, 650000, TEXT("DVI sending card. 1920 x 1200 input.")},
        {TEXT("MSD300"), 2, 1300000, 650000, TEXT("DVI sending card.")},

        HSeries(TEXT("H2"), 2, EOutput::Copper),
        HSeries(TEXT("H5"), 3, EOutput::Copper),
        HSeries(TEXT("H9"), 5, EOutput::Copper),
        HSeries(TEXT("H9 Enhanced"), 10, EOutput::Copper),
        HSeries(TEXT("H15"), 10, EOutput::Copper),
        HSeries(TEXT("H15 Enhanced"), 16, EOutput::Copper),
        HSeries(TEXT("H20"), 20, EOutput::Copper),
        HSeries(TEXT("H2 (16+2)"), 2, EOutput::Copy8),
        HSeries(TEXT("H5 (16+2)"), 3, EOutput::Copy8),
        HSeries(TEXT("H9 (16+2)"), 5, EOutput::Copy8),
        HSeries(TEXT("H9 Enhanced (16+2)"), 10, EOutput::Copy8),
        HSeries(TEXT("H15 (16+2)"), 10, EOutput::Copy8),
        HSeries(TEXT("H15 Enhanced (16+2)"), 16, EOutput::Copy8),
        HSeries(TEXT("H20 (16+2)"), 20, EOutput::Copy8),
        HSeries(TEXT("H2 (4 OPT)"), 2, EOutput::Fiber8),
        HSeries(TEXT("H5 (4 OPT)"), 3, EOutput::Fiber8),
        HSeries(TEXT("H9 (4 OPT)"), 5, EOutput::Fiber8),
        HSeries(TEXT("H9 Enhanced (4 OPT)"), 10, EOutput::Fiber8),
        HSeries(TEXT("H15 (4 OPT)"), 10, EOutput::Fiber8),
        HSeries(TEXT("H15 Enhanced (4 OPT)"), 16, EOutput::Fiber8),
        HSeries(TEXT("H20 (4 OPT)"), 20, EOutput::Fiber8),
        HSeries(TEXT("H2 (4 OPT Enhanced)"), 2, EOutput::Fiber10),
        HSeries(TEXT("H5 (4 OPT Enhanced)"), 3, EOutput::Fiber10),
        HSeries(TEXT("H9 (4 OPT Enhanced)"), 5, EOutput::Fiber10),
        HSeries(TEXT("H9 Enhanced (4 OPT Enhanced)"), 10, EOutput::Fiber10),
        HSeries(TEXT("H15 (4 OPT Enhanced)"), 10, EOutput::Fiber10),
        HSeries(TEXT("H15 Enhanced (4 OPT Enhanced)"), 16, EOutput::Fiber10),
        HSeries(TEXT("H20 (4 OPT Enhanced)"), 20, EOutput::Fiber10),

        {TEXT("TU15 Pro"), 4, 2600000, 650000, TEXT("Playback and scaling. 4096 x 1920 axis limits.")},
        {TEXT("TU20 Pro"), 6, 3900000, 650000, TEXT("Playback and scaling. 4096 x 1920 axis limits.")},
        {TEXT("TU4K Pro"), 20, 13000000, 650000, TEXT("Scaled output. For 1:1 mapping select pixel-to-pixel."), EOutput::Copy10},
        {TEXT("TU4K Pro (pixel-to-pixel)"), 20, 8800000, 650000, TEXT("Native pixel mapping with scaling off."), EOutput::Copy10},
        {TEXT("TU40 Pro"), 20, 13000000, 650000, TEXT("Scaled output. For 1:1 mapping select pixel-to-pixel."), EOutput::Copy10},
        {TEXT("TU40 Pro (pixel-to-pixel)"), 20, 8800000, 650000, TEXT("Native pixel mapping with scaling off."), EOutput::Copy10},
        {TEXT("MBOX600 Pro"), 4, 2600000, 650000, TEXT("Industrial player with scaling enabled.")},
        {TEXT("TB10 Plus"), 1, 650000, 650000, TEXT("Taurus playback. Includes GL variant.")},
        {TEXT("T10 Plus"), 1, 650000, 650000, TEXT("Taurus playback. Includes GL variant.")},
        {TEXT("TB20 Plus"), 1, 650000, 650000, TEXT("Taurus playback.")},
        {TEXT("TB30"), 1, 650000, 650000, TEXT("Taurus playback. Second port is backup.")},
        {TEXT("T30"), 1, 650000, 650000, TEXT("Taurus playback. Second port is backup.")},
        {TEXT("TB40"), 2, 1300000, 650000, TEXT("Taurus playback.")},
        {TEXT("TB50"), 2, 1300000, 650000, TEXT("Taurus playback.")},
        {TEXT("T50"), 2, 1300000, 650000, TEXT("Taurus playback.")},
        {TEXT("TB60"), 4, 2300000, 650000, TEXT("Taurus playback.")},
        {TEXT("T60"), 4, 2300000, 650000, TEXT("Taurus playback.")},
        {TEXT("TCC160"), 1, 650000, 650000, TEXT("Ethernet cascade mode. Direct HUB outputs have lower limits.")},

        // Retained for touring inventory even where the Pro series replaced it.
        {TEXT("VX400"), 4, 2600000, 650000, TEXT("Legacy VX series."), EOutput::Copy10},
        {TEXT("VX600"), 6, 3900000, 650000, TEXT("Legacy VX series."), EOutput::Copy10},
        {TEXT("VX1000"), 10, 6500000, 650000, TEXT("Legacy VX series."), EOutput::Copy10},
        {TEXT("VX16s"), 16, 10400000, 650000, TEXT("16 independent Ethernet outputs. Use paired converters.")}
    };

    inline const FProcessor* FindProcessor(const FString& Model)
    {
        for (const FProcessor& P : Processors)
            if (Model.Equals(P.Model, ESearchCase::IgnoreCase)) return &P;
        return nullptr;
    }

    inline const FExtender* FindExtender(const FString& Model)
    {
        for (const FExtender& E : Extenders)
            if (Model.Equals(E.Model, ESearchCase::IgnoreCase)) return &E;
        return nullptr;
    }

    inline constexpr bool RequiresFiber(const FProcessor& P)
    {
        return P.Output == EOutput::Fiber8 || P.Output == EOutput::Fiber10 ||
               P.Output == EOutput::Fiber40 || P.Output == EOutput::FourOpt5;
    }

    // A native link uses just the receiver. For a mismatched OPT encoding,
    // allow a transmitter/receiver pair only where copper outputs exist.
    inline constexpr bool NativeFiber(const FProcessor& P, const FExtender& E)
    {
        if (P.Output == EOutput::Copy40 || P.Output == EOutput::Fiber40)
            return E.Type == EConverter::CVT8;
        if (P.Output == EOutput::FourOpt5)
            return E.Type == EConverter::CVTX5;
        if (P.Output == EOutput::Copy8 || P.Output == EOutput::Fiber8)
            return E.Type == EConverter::CVT10 || E.Type == EConverter::CVT4K || E.Type == EConverter::CVTX1;
        if (P.Output == EOutput::Copy10 || P.Output == EOutput::Fiber10)
            return E.Type == EConverter::CVT10 || E.Type == EConverter::CVTX1;
        return false;
    }

    inline constexpr bool Compatible(const FProcessor& P, const FExtender& E)
    {
        return NativeFiber(P, E) || (!RequiresFiber(P) && P.PortGbps == 1 &&
            (E.Type == EConverter::CVT10 || E.Type == EConverter::CVT4K || E.Type == EConverter::Single));
    }

    inline constexpr int32 UsablePorts(const FProcessor& P, const FExtender& E)
    {
        if (!Compatible(P, E)) return 0;
        const bool Eight = P.Output == EOutput::Copy8 || P.Output == EOutput::Fiber8;
        const int32 Count = Eight && E.Ports == 10 ? 8 : E.Ports;
        return Count < P.Ports ? Count : P.Ports;
    }

    inline constexpr int32 PortLimit(const FProcessor& P, const FExtender* E = nullptr)
    {
        if (E && !Compatible(P, *E)) return 0;
        // CVTX's published 1G mode ceiling is 650k even with COEX.
        return E && E->Type == EConverter::CVTX1 && P.PixelsPerPort > 650000 ? 650000 : P.PixelsPerPort;
    }

    inline constexpr int32 FiberLinks(const FExtender& E, int32 ActivePorts)
    {
        if (ActivePorts <= 0) return 0;
        return E.Type == EConverter::CVT4K && ActivePorts <= 8 ? 1 : E.Links;
    }

    inline constexpr bool ValidCatalog()
    {
        for (const FProcessor& P : Processors)
        {
            if (P.Ports <= 0 || P.PortsPerCard <= 0 || P.Ports % P.PortsPerCard ||
                P.PixelsPerCard <= 0 || P.PixelsPerCard > int64(P.PortsPerCard) * P.PixelsPerPort ||
                P.TotalPixels != P.PixelsPerCard * (P.Ports / P.PortsPerCard)) return false;
            bool HasFiber = false;
            for (const FExtender& E : Extenders)
            {
                if (!Compatible(P, E)) continue;
                if (UsablePorts(P, E) <= 0 || UsablePorts(P, E) > E.Ports || PortLimit(P, &E) <= 0 ||
                    (RequiresFiber(P) && !NativeFiber(P, E))) return false;
                HasFiber = true;
            }
            if (P.Output != EOutput::Copper5 && !HasFiber) return false;
        }
        return true;
    }
    static_assert(ValidCatalog(), "Inconsistent NovaStar output or converter profile");
}
