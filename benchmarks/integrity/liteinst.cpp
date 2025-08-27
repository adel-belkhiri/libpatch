/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2025 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <liteinst.hpp>

static void mcount_entry(void)
{

}

static void mcount_exit(void)
{

}

__attribute__((constructor))
static void init_liteinst(void)
{
    auto p = liteinst::ProbeProvider::initializeGlobalProbeProvider(liteinst::ProviderType::LITEPROBES,
                                                                    nullptr, nullptr);

    liteinst::InstrumentationProvider i_provider("IProvider",
                                                 mcount_entry,
                                                 mcount_exit);

    p->registerInstrumentationProvider(i_provider);

    liteinst::Coordinates coords;

    coords.setFunction(liteinst::Function("safe_*"));

    coords.setProbePlacement(liteinst::ProbePlacement::BOUNDARY);

    auto pr = p->registerProbes(coords, "IProvider");
}
