// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// A planned instance simulated on the GPU: made once from a ready GPU
// object, a context and an instance planned in it (maul-vfx/plan.h), it
// holds each emitter's particles in device buffers. Each frame, after the
// context's step, mvfxGpuSim_AddPasses adds its passes to the frame the
// host builds, and mvfxGpuSim_Record records them once the frame is
// compiled. Nothing is read back in a step: each emitter's statistics
// record (its count and bounds) is the host's to read back, as late as its
// frames lag, and mvfxGpuSim_GetBounds maps it to the world. What it does
// not run yet is refused when it is made.

#ifndef MAUL_VFX_RHI_SIM_H
#define MAUL_VFX_RHI_SIM_H

#include "maul-rhi/resources.h"
#include "maul-vfx-rhi/gpu.h"
#include "maul-vfx/output.h"
#include "maul-vfx/plan.h"

#ifdef __cplusplus
extern "C"
{
#endif

    // A planned instance's particles on the GPU.
    typedef struct mvfxGpuSim mvfxGpuSim;

    // How a simulation is made. Build it with mvfxDefaultGpuSimDef.
    typedef struct mvfxGpuSimDef
    {
        uint32_t cookie;
        // Its memory; its functions call none of the part's functions,
        // nor change the context the simulation reads.
        mvfxAllocator allocator;
        // A GPU object with the effect's pipelines built
        // (mvfxGpu_GetEffectReadiness), which outlives the simulation.
        mvfxGpu* gpu;
        // The context, the instance's effect, and the instance, planned.
        const mvfxContext* context;
        mvfxEffectId effect;
        mvfxInstanceId instance;
        // The bytes each emitter, each gas taking the instance's colliders
        // as obstacles and each shallow surface standing on the instance's
        // terrain keeps for the grids its instance's colliders read
        // (mvfxInstance_SetColliders: heightfields and distance grids),
        // their values as stored (mvfxGridView's bytes, each rounded up to
        // 4, each grid once), as mvfxContext_GetGpuHostGridBytes counts them; 0
        // for none.
        int64_t hostGridBytes;
        // The bytes each emitter of a mesh shape keeps for its mesh beyond
        // the one it spawns from at the simulation's creation (room for
        // mvfxInstance_SetEmitterMesh to bind a larger one), as
        // mvfxMesh_GetGpuBytes counts a mesh's, at most MVFX_GPU_MESH_BYTES;
        // 0 for the mesh at creation's alone.
        int64_t hostMeshBytes;
    } mvfxGpuSimDef;

// The most bytes a mesh shape's mesh takes on the GPU.
#define MVFX_GPU_MESH_BYTES (INT64_C(1) << 30)

// The cookie of a simulation def, which its default sets and
// mvfxCreateGpuSim checks.
#define MVFX_GPU_SIM_DEF_COOKIE 0x6D767373u

    // Why a simulation was refused: the first emitter it cannot run, and
    // the features of it the part does not run yet. Contacts
    // (MVFX_FEATURE_CONTACTS) are refused beside anything that kills
    // within a step (kill rules, colliders that kill, an attractor's kill
    // radius), whose killed the CPU path's contacts still see, and beside
    // ribbons and beams, whose points the CPU path takes before contacts
    // move the births. Rigid particles (MVFX_FEATURE_RIGID) are refused
    // beside anything that kills within a step. Bodies that meet
    // each other (maxBodyContacts above 0) run an emitter's step in one workgroup
    // (its pairs found and solved colour by colour, its sleepers woken by
    // touch and its islands settled, as the CPU path's), so they use one
    // compute unit of the device however many there are. gas names the
    // first gas the part does not run, -1 for none (every gas of an
    // effect that can be planned runs), and emitter is then -1; water
    // names the first water surface it does not run, -1 for none (every
    // surface of an effect that can be planned runs), and emitter and gas
    // are then -1.
    typedef struct mvfxGpuRefusal
    {
        int32_t emitter;
        uint64_t features;
        int32_t gas;
        int32_t water;
    } mvfxGpuRefusal;

    // An emitter's particles: a buffer of 32-bit words, arrays of the
    // capacity each, words of them in all: the emitter's arrays as the CPU
    // path stores them (mvfxEmitterView.arrays: binary32 values, the
    // birth tick, serial, collisions, frame and mesh as words; values
    // over life not applied), then the death tick (low, high word) and a
    // word the step uses; and its statistics record,
    // MVFX_GPU_STATISTICS_WORDS words of the last recorded step: the live
    // count first, then what the step uses and the bounds, which
    // mvfxGpuSim_GetBounds reads; a word the emitter does not keep (one of
    // a kind it is not, from MVFX_GPU_EVENT_SERIALS on) holds 0. A slot
    // past the live count is undefined, and a host reads none: only the
    // first live count of each array. A world-space emitter's places are
    // offsets from its anchor: the anchor after of the plan of the last
    // recorded step, which the host keeps where it draws a frame without a
    // step, as a later plan may have moved on. Its events of the frame,
    // when it writes any (a null buffer otherwise; a frame split into
    // steps gives theirs one after another, as the CPU path's context
    // step): from word
    // eventFirst of the events buffer, MVFX_GPU_EVENT_WORDS words each, as
    // many as the statistics record's word MVFX_GPU_EVENTS_WRITTEN (at
    // most eventCapacity; those past it in the next word; the entries
    // after them undefined, not to be read): kind | killed
    // << 8, serial, tick (low, high word), place (binary32 offsets from the
    // same anchor, in the world), velocity, normal, colour, size,
    // then eight words the part uses; in the order the CPU path's
    // mvfxInstance_GetEvents gives them. Contacts are decided on places,
    // which the GPU holds to a tolerance of the CPU path's: a particle
    // whose path passes that close to a surface may touch it on one path
    // only, and with it its collision event, the life or the kill the
    // contact takes, and the births a spawner gives for it; contacts
    // clear of a surface are the CPU path's. A rigid body's friction holds
    // or lets go, and its strikes bounce or not, by its contacts' loads and
    // speeds, which its masses (binary32 here, binary64 on the CPU path)
    // part by their rounding: a body touching a surface may take the other
    // on one path, and with it its velocities, its strike's event and the
    // life the strike takes. A contact's tick is
    // found from its share of the move in binary32, within a thousandth of
    // a step of the CPU path's: births a spawner gives for a contact whose
    // tick differs may differ in count and values, those for every other
    // event are the CPU path's but for their serials, moved by the births
    // that differ (mvfxEventSpawn). A ribbon's break by distance is decided
    // on places too: a birth whose gap to its ribbon's youngest point lies
    // that close to the break distance may break the ribbon on one path
    // only, its ribbon then joined or started apart from the CPU path's,
    // and every id the counter gives after it one apart; the ribbons are
    // the CPU path's but for their ids and at such births. Distances along
    // a ribbon are within the tolerance of the CPU path's. Its plexus links
    // of the step, when it has them (a null buffer otherwise): two words
    // each, the owner's index in the particles then the other's, as many as
    // the statistics record's word MVFX_GPU_LINKS (at most linkCapacity,
    // the def's maxLinks; the entries after them undefined, not to be
    // read), in the order the CPU path's links take. Links
    // are decided on places too: a pair that close to the distance may link
    // on one path only; from the same places the links are the CPU path's.
    // So are the cells a liquid gas fills and those a surface gas finds a
    // particle in reach of: one that close to a cell's edge may fill the
    // cell beside it on one path, and with it part the pressure and the
    // velocities about it, and one that close to the reach may count for a
    // cell on one path only.
    typedef struct mvfxGpuParticles
    {
        mrhiBufferId particles;
        mrhiBufferId statistics;
        int32_t capacity;
        int32_t words;
        mrhiBufferId events;
        uint32_t eventFirst;
        int32_t eventCapacity;
        mrhiBufferId links;
        int32_t linkCapacity;
    } mvfxGpuParticles;

// The words of an event in an events buffer, and the statistics record's
// word holding the frame's count of events written (the next, those
// dropped).
#define MVFX_GPU_EVENT_WORDS    28
#define MVFX_GPU_EVENTS_WRITTEN 28

// For an emitter that spawns from events, the statistics record's words
// holding the serials its event births took (two words), then the step's
// event births dropped (past its spawning's capacity) and births past its
// births' room (twice its capacity).
#define MVFX_GPU_EVENT_SERIALS 34

// For an emitter whose births join ribbons, the statistics record's word
// counting the ribbon breaks the GPU made (a birth farther than the break
// distance from its ribbon's youngest point) since the instance was last
// cleared: the emitter's ribbon counter is its plan's (the host's breaks)
// plus it.
#define MVFX_GPU_RIBBON_BREAKS 38

// For an emitter that finds its neighbors (mvfxNeighborDef) or is a
// liquid (mvfxLiquidDef), the statistics record's word counting the
// queries its cap stopped since the instance was last cleared
// (mvfxEmitterStats.cappedNeighborQueryCount on the CPU path).
#define MVFX_GPU_CAPPED_NEIGHBOR_QUERY_COUNT 46

// For an emitter with particle contacts (mvfxContactDef), the statistics
// record's word counting the particles whose contacts in a step's first
// pass were more than the most, since the instance was last cleared
// (mvfxEmitterStats.contactCappedParticleCount on the CPU path).
#define MVFX_GPU_CONTACT_CAPPED_PARTICLE_COUNT 47

// For an emitter with plexus links (mvfxPlexusDef), the statistics
// record's words holding the step's links (the first of the links
// buffer's, at most its capacity) and the links dropped past either most
// since the instance was last cleared (mvfxEmitterStats.linksDropped on
// the CPU path).
#define MVFX_GPU_LINKS         48
#define MVFX_GPU_LINKS_DROPPED 49

// For an emitter of units that tear (mvfxUnitDef.tearStrain), the
// statistics record's word counting their tears since the instance was
// last cleared (mvfxEmitterStats.tearCount on the CPU path).
#define MVFX_GPU_TEAR_COUNT 50

// For an emitter of units that collide with themselves
// (mvfxUnitDef.selfThickness), the statistics record's word counting the
// points with more candidates than the most since the instance was last
// cleared (mvfxEmitterStats.selfContactCappedPointCount on the CPU path).
#define MVFX_GPU_SELF_CONTACT_CAPPED_POINT_COUNT 51

// For an emitter of rigid particles, the statistics record's word counting
// their contacts dropped past the most a body takes since the instance was
// last cleared (mvfxEmitterStats.rigidContactsDropped on the CPU path; a
// contact is decided on places, so one at the margin of a surface may
// count on one path only).
#define MVFX_GPU_RIGID_CONTACTS_DROPPED 52

// For an emitter of rigid hulls, the statistics record's word counting
// their polytope searches stopped at their cap since the instance was last
// cleared (mvfxEmitterStats.rigidSearchStopCount on the CPU path; the GPU's
// searches run in binary32, so one near its cap may stop on one path
// only).
#define MVFX_GPU_RIGID_SEARCH_STOP_COUNT 53

// For an emitter of rigid particles that meet each other, the statistics
// record's word counting the bodies with more bodies within reach to
// meet than MVFX_MAX_BODY_CANDIDATES, once a substep each, since the
// instance was last cleared
// (mvfxEmitterStats.rigidCandidateCappedBodyCount on the CPU path; a body
// within reach is decided on places, so one at its edge may count on one
// path only).
#define MVFX_GPU_RIGID_CANDIDATE_CAPPED_BODY_COUNT 54

// For an emitter of rigid hulls, the statistics record's word counting
// the hulls born past MVFX_MAX_HULL_REACH, killed as they were born, since
// the instance was last cleared (mvfxEmitterStats.valueKillCount on the
// CPU path, which runs no host module for a planned instance).
#define MVFX_GPU_VALUE_KILL_COUNT 55

// For an emitter of rigid particles that meet each other, the statistics
// record's word counting the bodies that met no other, since those before
// them had filled the pool of contacts, once a substep each, since the
// instance was last cleared. Their pairs are still looked through once, to
// be counted, so a pile here costs what overlaps in it
// (mvfxEmitterStats.rigidPoolFullBodyCount on the CPU path; a contact is
// decided on places, so one at the margin of a surface may fill the pool a
// body sooner on one path).
#define MVFX_GPU_RIGID_POOL_FULL_BODY_COUNT 56

// The words of an emitter's statistics record (for an emitter whose
// ribbons pin a head, its words from 39 hold the head, which
// mvfxGpuSim_GetBounds joins as the CPU path's bounds do).
#define MVFX_GPU_STATISTICS_WORDS 57

    /// Returns the default simulation def: the C library's allocation, no
    /// GPU object, context or instance.
    ///
    /// @return The def, with a valid cookie.
    /// @par Thread safety
    /// Safe from any thread.
    MVFX_RHI_API mvfxGpuSimDef mvfxDefaultGpuSimDef(void);

    /// Makes a simulation of a planned instance: each emitter's buffers on
    /// the GPU object's device; an emitter that sorts its records by place
    /// keeps 16 bytes a particle of its capacity and 2,048 a block of 1,024
    /// of them for the sort (one that carries lights and does not sort, 8
    /// a block for its lights' counts), one that writes events 48 bytes a particle of
    /// its capacity, 20 a block of its scan (a block for 1,024 of three
    /// times its capacity), 112 an event of its capacity of them and 1,952
    /// for their numbers; one coupled to a water surface the same 48 and
    /// 20 where it writes none, and 32 bytes more a particle of its
    /// capacity and 32 more for its crossings' facts and list; one that
    /// spawns from another's events the same
    /// 48 and 20 where it writes none, 140 an event of its source's event
    /// capacity and 64 more for the region's counts, 96 more a particle of
    /// its capacity for its plan's births staged, and 64 a birth from
    /// events a step takes (to twice its capacity) for their records; one
    /// whose particles are queried for neighbors 24 bytes a particle of
    /// its capacity, 18,432 a block of 1,024 of them for its grid's sorted
    /// keys and digit counts, and 756 more; one that finds neighbors in
    /// another's grid, or steers, 752 for its numbers; one that keeps its
    /// particles apart 28 bytes a particle of its capacity, 18,432 a block
    /// of 1,024 of them for its contact grid's sorted keys and digit
    /// counts, and 2,016 more for its numbers and counts; one with plexus
    /// links 12 bytes a particle of its capacity, 18,432 a block of 1,024
    /// of them for its link grid's sorted keys and digit counts, 112 a
    /// link of its most (mvfxPlexusDef.maxLinks: the links, and the
    /// scratch their output takes) and 48 for its numbers; one of units
    /// that collide with themselves 28 bytes a particle of its capacity
    /// and 4 more a candidate of its most (mvfxUnitDef.maxSelfContacts),
    /// 18,432 a block of 1,024 of them for its self grid's sorted keys and
    /// digit counts, and 112 for its numbers and counts; one whose forces
    /// follow a gas 4 bytes a face of each gas it follows (each axis's
    /// faces across it, through the last axis of more than one cell), its
    /// faces copied there each step; one coupled to a water surface 8
    /// bytes a cell of it and, of shallow water, 4 a face (each axis's
    /// faces across it), its fields copied there each step; one
    /// splatting into a gas 40 bytes a
    /// particle of its capacity (rounded up to blocks of 1,024) and 2,048
    /// a block for its particles in the box and their sort by cell, 8 a
    /// cell of the gas and 8 more for the cells' runs, and 96 for its
    /// numbers; one with a particle liquid 16 bytes a particle of its
    /// capacity (rounded up to blocks of 1,024) and 2,048 a block for its
    /// grid's sorted keys and digit counts, 28 a particle for its
    /// multipliers, scratch velocities and curls, and 96 for its numbers;
    /// one whose particles are a liquid gas's 76 bytes a particle of its
    /// capacity (rounded up to blocks of 1,024) and 2,048 a block for its
    /// particles in the box, their sort by cell and the values they carry,
    /// 8 a cell of the gas and 8 more for the cells' runs, 8 a face of the
    /// gas for the faces of liquid, and 96 for its numbers.
    /// A gas keeps 8 bytes a face
    /// (each axis's faces across it) and 24 a cell of its own for its
    /// fields, 4 more a cell with obstacles for their solids and, for its
    /// work, the larger of 4 bytes a face (an axis of one cell none) and
    /// 12 a cell, and 4 more; 16 a cell and 8 a face of each
    /// level of its multigrid (its own the first) for its solve, and a
    /// liquid gas 4 more a cell of each for its cells of liquid; the grids
    /// its forces and its own obstacles read (mvfxGridView's bytes, each
    /// rounded up to 4, each grid once) and, taking the instance's
    /// colliders as obstacles, the room hostGridBytes says; and 10,384 for
    /// its numbers, statistics and reads. A water surface keeps 16 bytes a
    /// cell for its fields (shallow water 8 more a face of each axis's
    /// faces across it), 2,852 for its numbers, statistics and reads, 16
    /// for its crossings' sum and, for each emitter coupled to it, 8 bytes
    /// a particle of its capacity and 32 more for its crossings' list, and
    /// for shallow water the grid its terrain reads (its own, or the room
    /// hostGridBytes says for the instance's). An effect with a liquid gas,
    /// whose frames may split into steps (mvfxInstance_GetPlanSteps), keeps
    /// from its allocator its host state of each emitter, each gas and each
    /// water surface (about 30 KiB an emitter, 13 KiB a gas, 9 KiB a
    /// surface, with their arrays of passes) once
    /// more for each step after the first it may split into
    /// (MVFX_MAX_PLAN_STEPS), every step sharing the device buffers.
    ///
    /// @param def         The def, from mvfxDefaultGpuSimDef.
    /// @param simOut      Receives the simulation; NULL on failure.
    /// @param refusalOut  Optional: receives why it was refused, an emitter
    ///                    of -1 otherwise.
    /// @return `mvfx_success`; `mvfx_errorInvalid` for a NULL argument, a
    ///         def without its cookie or a GPU object, an allocator with
    ///         one of its two functions alone, or an instance that is not
    ///         planned; `mvfx_errorStale` for an
    ///         instance or effect that is gone; `mvfx_errorUnsupported` for
    ///         an effect it does not run yet (refusalOut says why);
    ///         `mvfx_errorState` for an effect whose pipelines are not all
    ///         built, or why one of them failed
    ///         (mvfxGpu_GetEffectReadiness);
    ///         `mvfx_errorCapacity` when the allocator fails; when the
    ///         device refuses a buffer or a texture, Maul RHI's status
    ///         where the family shares it (`mvfx_errorCapacity` for a
    ///         budget or memory that ran out,
    ///         `mvfx_errorUnsupported`, `mvfx_errorState` for a device not
    ///         ready yet, `mvfx_errorBusy` for a call from inside the
    ///         device's allocator), `mvfx_errorPlatform` otherwise.
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxCreateGpuSim(const mvfxGpuSimDef* def,
                                                            mvfxGpuSim** simOut,
                                                            mvfxGpuRefusal* refusalOut);

    /// Destroys a simulation: its buffers. No frame of the device may
    /// still use them. Called again from its allocator while it releases
    /// the simulation's memory, it does nothing.
    ///
    /// @param sim  The simulation; NULL does nothing.
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_RHI_API void mvfxDestroyGpuSim(mvfxGpuSim* sim);

    /// Counts the bytes of the grids a set of the instance's colliders
    /// reads, the room mvfxGpuSimDef.hostGridBytes must keep for them:
    /// each heightfield's and distance grid's grid once, its bytes
    /// (mvfxGridView) rounded up to 4.
    ///
    /// @param context    The context that owns the grids.
    /// @param colliders  The colliders, as for mvfxInstance_SetColliders;
    ///                   NULL when count is 0.
    /// @param count      How many, 0 to MVFX_MAX_COLLIDERS.
    /// @param bytesOut   Receives the bytes; 0 on failure.
    /// @return `mvfx_success`; `mvfx_errorInvalid` for a NULL context or
    ///         bytesOut, a negative count or NULL colliders with a count;
    ///         `mvfx_errorLimit` for a count past MVFX_MAX_COLLIDERS;
    ///         `mvfx_errorStale` for a grid that is gone.
    /// @par Thread safety
    /// Safe from any thread; the context is used by one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult
    mvfxContext_GetGpuHostGridBytes(const mvfxContext* context, const mvfxCollider* colliders,
                                    int32_t count, int64_t* bytesOut);

    /// Counts the bytes a mesh takes on the GPU for a mesh shape's mode,
    /// the room mvfxGpuSimDef.hostMeshBytes keeps for it: 16, 24 a vertex,
    /// and for each element the mode chooses among (each vertex for
    /// mvfx_meshVertices) 4 a vertex index and 8.
    ///
    /// @param context   The context that owns the mesh.
    /// @param mesh      The mesh.
    /// @param mode      The mesh shape's mode.
    /// @param bytesOut  Receives the bytes; 0 on failure.
    /// @return `mvfx_success`; `mvfx_errorInvalid` for a NULL context or
    ///         bytesOut or a mode out of range; `mvfx_errorStale` for a mesh
    ///         that is gone.
    /// @par Thread safety
    /// Safe from any thread; the context is used by one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxMesh_GetGpuBytes(const mvfxContext* context,
                                                                mvfxMeshId mesh, mvfxMeshMode mode,
                                                                int64_t* bytesOut);

    /// Binds another mesh to the simulation's instance's emitter of a mesh
    /// shape, as mvfxInstance_SetEmitterMesh does, when it fits the room
    /// the simulation keeps for the emitter's mesh (the mesh at creation's
    /// or the def's hostMeshBytes, whichever is more): a mesh too large is
    /// refused here, at setup, rather than refusing every step after.
    ///
    /// @param sim      The simulation.
    /// @param context  Its context, which the binding changes.
    /// @param emitter  The emitter's index in its effect.
    /// @param mesh     The mesh, of the elements the emitter's mode needs.
    /// @return `mvfx_success`; `mvfx_errorInvalid` for a NULL argument,
    ///         another context, an emitter out of range or not of a mesh
    ///         shape, or a mesh without the elements its mode needs;
    ///         `mvfx_errorStale` for a mesh or an instance that is gone;
    ///         `mvfx_errorCapacity` for a mesh past the room (unbound);
    ///         `mvfx_errorBusy` while the simulation is destroyed or from
    ///         the context's host code.
    /// @par Thread safety
    /// Safe from any thread; the context and the device are used by one
    /// thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxGpuSim_SetEmitterMesh(mvfxGpuSim* sim,
                                                                     mvfxContext* context,
                                                                     int32_t emitter,
                                                                     mvfxMeshId mesh);

    /// Gives the textures of the frame open that the next
    /// mvfxGpuSim_AddPasses binds for the emitters whose collision meets
    /// the instance's depth image (mvfxInstance_SetDepthImage, which may
    /// come without pixels for a planned instance): the depth the host
    /// rendered, a `Depth32Float` or `DepthStencil` texture of the image's
    /// size whose depth aspect is read, nearest pixel; and optionally the
    /// surface's normals in the view's space, an `Rgba32Float` or
    /// `Rgba16Float` texture of the same size, read likewise (a null id
    /// to make them from the depth). Each is read where the step's passes
    /// run; mvfxGpuSim_Record lets go of them.
    ///
    /// @param sim      The simulation.
    /// @param depth    The depth texture's id in the frame, or a null id.
    /// @param normals  The normal texture's id in the frame, or a null id
    ///                 (ignored without a depth texture).
    /// @return `mvfx_success`; `mvfx_errorInvalid` for a NULL simulation;
    ///         `mvfx_errorBusy` while it is destroyed (a call from its
    ///         allocator).
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxGpuSim_SetDepthTextures(mvfxGpuSim* sim,
                                                                       mrhiResourceId depth,
                                                                       mrhiResourceId normals);

    /// Adds the passes of the context's last step to the frame the host
    /// builds (after mrhiDevice_BeginFrame, before mrhiDevice_CompileFrame): a transfer
    /// pass and at most eight compute passes an emitter, more for one that
    /// writes events (mvfxGpuParticles) or has neighbors, contacts, units
    /// or a liquid. A step that can give no birth leaves out the passes
    /// only births need. An emitter in which nothing lives
    /// (mvfxEmitterPlan.idle) adds none from the second such step on: its
    /// buffers and its record stay as the first left them, empty, and
    /// nothing is uploaded for it. It reads the instance's
    /// plans, which must stay until mvfxGpuSim_Record. A program with more
    /// than one simulation gives them all to mvfxGpu_AddSimPasses in one
    /// call instead: added one by one, each waits for the one before. A step whose
    /// instance's grids pass the room the def keeps adds no pass: the
    /// particles stay as they were, the step's plans unsimulated.
    ///
    /// @param sim  The simulation.
    /// @return `mvfx_success`; `mvfx_errorInvalid` for a NULL simulation;
    ///         `mvfx_errorStale` for an instance that is gone;
    ///         `mvfx_errorState` when the device refuses a pass or an
    ///         import (no frame open), or when an emitter meets the
    ///         instance's depth image and no depth texture was given
    ///         (mvfxGpuSim_SetDepthTextures); `mvfx_errorBusy` while it is
    ///         destroyed (a call from its allocator); `mvfx_errorCapacity`
    ///         when the grids the instance's colliders read pass the def's
    ///         hostGridBytes, or a mesh shape's mesh its room;
    ///         `mvfx_errorLimit` for an emitter of rigid hulls kept out of a
    ///         box or a sphere past MVFX_MAX_PLANNED_COLLIDER in the
    ///         particles' space at the step, checked at every step (the
    ///         frame is the host's to drop; the step after is taken again).
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxGpuSim_AddPasses(mvfxGpuSim* sim);

// The record passes an emitter takes in a frame.
#define MVFX_GPU_RECORD_PASSES 4

    // Where an emitter's records go (mvfxGpuSim_AddRecords). Build it with
    // mvfxDefaultGpuRecordsDef.
    typedef struct mvfxGpuRecordsDef
    {
        uint32_t cookie;
        // The emitter, and the layout its records take: a stride that is a
        // multiple of 4 bytes, no ribbon or neighbor field.
        int32_t emitter;
        mvfxLayoutId layout;
        // The view positions are made relative to (its origin) and a sort
        // by place measures from (its eye and forward direction): each
        // coordinate of the origin and the eye at most 2^52 in size, the
        // directions finite.
        mvfxView view;
        // A storage buffer of the frame open the records go into, from a
        // byte that is a multiple of 4, at most capacity of them.
        mrhiResourceId records;
        uint64_t offset;
        int64_t capacity;
        // Optionally a storage buffer of the frame and a byte (a multiple
        // of 4) the record count goes to as a 32-bit word: the live count
        // held to the capacity; a null id for none.
        mrhiResourceId count;
        uint64_t countOffset;
    } mvfxGpuRecordsDef;

// The cookie of a records def, which its default sets and
// mvfxGpuSim_AddRecords checks.
#define MVFX_GPU_RECORDS_DEF_COOKIE 0x6D767264u

    /// Returns the default records def: emitter 0, no buffer yet.
    ///
    /// @return The def, with a valid cookie.
    /// @par Thread safety
    /// Safe from any thread.
    MVFX_RHI_API mvfxGpuRecordsDef mvfxDefaultGpuRecordsDef(void);

    /// Adds the passes writing an emitter's records to the frame the host
    /// builds, as mvfxInstance_WriteParticles writes them on the CPU path,
    /// in the emitter's order: a transfer pass and a compute pass, and 9
    /// compute passes more for a sort by place (the view's eye and forward
    /// direction its measure's). What a host may rely on of a sorted
    /// emitter: the records are the CPU path's by serial (a cut's border
    /// may differ by particles within a tolerance of its measure), each
    /// matching its serial's, and through the CPU path's measures the
    /// order never falls by more than a relative 1e-5; the CPU path's
    /// order is exact, so the two paths' frames may swap particles whose
    /// measures lie that close, and no more. The passes come after
    /// the step's passes of the frame (mvfxGpuSim_AddPasses) or, without them,
    /// reading the particles the last recorded step left; mvfxGpuSim_Record
    /// records them, and the next mvfxGpuSim_AddPasses lets go of those of
    /// a frame the host dropped. At most MVFX_GPU_RECORD_PASSES an emitter
    /// a frame, its ribbon passes (mvfxGpuSim_AddRibbons) among them. An emitter without particles
    /// at the instance's quality level writes no record; its count, if asked for, is 0.
    ///
    /// @param sim  The simulation.
    /// @param def  Where the records go, from mvfxDefaultGpuRecordsDef.
    /// @return `mvfx_success`; `mvfx_errorInvalid` for a NULL argument, a
    ///         def without its cookie, an emitter out of range, a layout
    ///         whose stride is not a multiple of 4 or with a field the part
    ///         does not write, an offset not a multiple of 4, a negative
    ///         capacity, a null records buffer, or a view whose origin or
    ///         eye is out of range or whose directions are not finite;
    ///         `mvfx_errorStale` for a layout or an instance that is gone;
    ///         `mvfx_errorLimit` past MVFX_GPU_RECORD_PASSES for the
    ///         emitter this frame; `mvfx_errorState` when the device
    ///         refuses a pass or an import (no frame open);
    ///         `mvfx_errorBusy` while it is destroyed (a call from its
    ///         allocator).
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxGpuSim_AddRecords(mvfxGpuSim* sim,
                                                                 const mvfxGpuRecordsDef* def);

    // Where an emitter's lights go (mvfxGpuSim_AddLights). Build it with
    // mvfxDefaultGpuLightsDef.
    typedef struct mvfxGpuLightsDef
    {
        uint32_t cookie;
        int32_t emitter;
        // The view the lights' positions are made relative to (its
        // origin's coordinates each at most 2^52 in size).
        mvfxView view;
        // A storage buffer of the frame open the lights go into, as
        // mvfxLight (32 bytes each), from a byte that is a multiple of 4,
        // at most capacity of them.
        mrhiResourceId lights;
        uint64_t offset;
        int64_t capacity;
        // Optionally a storage buffer of the frame and a byte (a multiple
        // of 4) the light count goes to as a 32-bit word: every light there
        // is, as mvfxInstance_WriteLights counts them; a null id for none.
        mrhiResourceId count;
        uint64_t countOffset;
    } mvfxGpuLightsDef;

// The cookie of a lights def, which its default sets and
// mvfxGpuSim_AddLights checks.
#define MVFX_GPU_LIGHTS_DEF_COOKIE 0x6D76726Cu

    /// Returns the default lights def: emitter 0, no buffer yet.
    ///
    /// @return The def, with a valid cookie.
    /// @par Thread safety
    /// Safe from any thread.
    MVFX_RHI_API mvfxGpuLightsDef mvfxDefaultGpuLightsDef(void);

    /// Adds the passes writing the lights an emitter's particles carry to
    /// the frame the host builds, as mvfxInstance_WriteLights writes them
    /// on the CPU path: every particle whose serial's low word is a
    /// multiple of its light def's every, in the pool's order, the first
    /// capacity of them: a transfer pass and three compute passes (each
    /// block's carriers counted, the counts scanned, the lights written).
    /// It is a record pass of the emitter's (MVFX_GPU_RECORD_PASSES), the
    /// same frames and order as mvfxGpuSim_AddRecords. An emitter without
    /// lights or without particles at the instance's quality level writes
    /// none; its count, if asked for, is 0.
    ///
    /// @param sim  The simulation.
    /// @param def  Where the lights go, from mvfxDefaultGpuLightsDef.
    /// @return `mvfx_success`; `mvfx_errorInvalid` for a NULL argument, a
    ///         def without its cookie, an emitter out of range, an offset
    ///         not a multiple of 4, a negative capacity, a null lights
    ///         buffer, or a view whose origin is out of range;
    ///         `mvfx_errorStale` for an instance that is gone;
    ///         `mvfx_errorLimit` past MVFX_GPU_RECORD_PASSES for the
    ///         emitter this frame; `mvfx_errorState` when the device
    ///         refuses a pass or an import (no frame open);
    ///         `mvfx_errorBusy` while it is destroyed (a call from its
    ///         allocator).
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxGpuSim_AddLights(mvfxGpuSim* sim,
                                                                const mvfxGpuLightsDef* def);

// The most reads of a gas a frame (mvfxGpuSim_AddGasRead).
#define MVFX_GPU_GAS_READS 4

    // Where a gas's field goes (mvfxGpuSim_AddGasRead): the gas, the read
    // (mvfxInstance_ReadGasAs's), and a storage buffer of the frame open,
    // from a byte that is a multiple of 4, bytes long from there: at least
    // the read's last value's end.
    typedef struct mvfxGpuGasReadDef
    {
        uint32_t cookie;
        int32_t gas;
        mvfxGasRead read;
        mrhiResourceId target;
        uint64_t offset;
        uint64_t bytes;
    } mvfxGpuGasReadDef;

// The cookie of a gas read def, which its default sets and
// mvfxGpuSim_AddGasRead checks.
#define MVFX_GPU_GAS_READ_DEF_COOKIE 0x6D766772u

    /// Returns the default gas read def: gas 0, its density as float32 over
    /// one cell, no buffer yet.
    ///
    /// @return The def, with a valid cookie.
    /// @par Thread safety
    /// Safe from any thread.
    MVFX_RHI_API mvfxGpuGasReadDef mvfxDefaultGpuGasReadDef(void);

    /// Adds the passes writing a gas's field into a buffer to the frame the
    /// host builds, as mvfxInstance_ReadGasAs writes it on the CPU path
    /// (bytes of the buffer between the values, a pitch's padding, kept):
    /// a transfer pass and a compute pass, after the step's passes of the
    /// frame (mvfxGpuSim_AddPasses) or, without them, reading the fields
    /// the last recorded step left. mvfxGpuSim_Record records them, and the
    /// next mvfxGpuSim_AddPasses lets go of those of a frame the host
    /// dropped. At most MVFX_GPU_GAS_READS a gas a frame.
    ///
    /// @param sim  The simulation.
    /// @param def  Where the field goes, from mvfxDefaultGpuGasReadDef.
    /// @return `mvfx_success`; `mvfx_errorInvalid` for a NULL argument, a
    ///         def without its cookie, a gas out of range, a read out of
    ///         range for the gas (its field, format, box, range or pitches,
    ///         as mvfxInstance_ReadGasAs checks them), an offset not a
    ///         multiple of 4, a null buffer or bytes too few;
    ///         `mvfx_errorLimit` past MVFX_GPU_GAS_READS for the gas this
    ///         frame; `mvfx_errorState` when the device refuses a pass or
    ///         an import (no frame open); `mvfx_errorBusy` while it is
    ///         destroyed (a call from its allocator).
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxGpuSim_AddGasRead(mvfxGpuSim* sim,
                                                                 const mvfxGpuGasReadDef* def);

    /// Returns the passes an emitter's step adds at most
    /// (mvfxGpuSim_AddPasses), for a host to size its device's frame by
    /// (mrhiDeviceBudgets' framePasses): its own, and those of its neighbor
    /// grid, contacts, plexus links, units' self-collision and particle
    /// liquid when it has them. A particle liquid adds a pass, then each
    /// substep 11, three an iteration, two with viscosity and three with
    /// confinement: about 100 a step at its defaults, thousands at its
    /// most. A frame of an effect with a liquid gas takes them once for
    /// each step it splits into (mvfxInstance_GetPlanSteps), at most
    /// MVFX_MAX_PLAN_STEPS.
    ///
    /// @param sim      The simulation.
    /// @param emitter  The emitter's index in its effect.
    /// @return The passes; 0 for a NULL simulation, an emitter out of
    ///         range or one of no room.
    /// @par Thread safety
    /// Safe from any thread.
    MVFX_RHI_API int32_t mvfxGpuSim_GetEmitterPasses(const mvfxGpuSim* sim, int32_t emitter);

    /// Returns the passes a gas's step adds at most (mvfxGpuSim_AddPasses),
    /// for a host to size its device's frame by (mrhiDeviceBudgets'
    /// framePasses): a transfer pass, two compute passes a level of its
    /// multigrid at its first step and after a clear (each step with
    /// obstacles, after one marking their solids), one for its holds, and
    /// for each substep five (two more under vorticity confinement, four
    /// more carrying by MacCormack's, one more with a burn, two more with
    /// obstacles), with a solve one more (two in a sealed box whose burn
    /// expands) and six a level above the levels of at most 512 cells and
    /// one for those a cycle; with emitters splatting into it, ten a step
    /// for each (its particles keyed, sorted and their runs found) and,
    /// each substep, one more and two for each. A liquid gas takes one
    /// step in place of its substeps: ten for its emitter's particles
    /// keyed, sorted and their runs found, one a level of its multigrid
    /// marking its cells of liquid, one gathering the particles' velocities
    /// (one more with obstacles), the solve as a substep's, and five for
    /// the faces of liquid kept, the velocity extended two cells into the
    /// air, the walls closed and the particles' velocities read back; its
    /// read back says whether it holds anything. A frame of an effect with
    /// a liquid gas takes a gas's passes once for each step it splits into
    /// (mvfxInstance_GetPlanSteps), at most MVFX_MAX_PLAN_STEPS.
    ///
    /// @param sim  The simulation.
    /// @param gas  The gas's index in its effect.
    /// @return The passes; 0 for a NULL simulation or a gas out of range.
    /// @par Thread safety
    /// Safe from any thread.
    MVFX_RHI_API int32_t mvfxGpuSim_GetGasPasses(const mvfxGpuSim* sim, int32_t gas);

    /// Counts the bytes of commands a step takes at most
    /// (mvfxGpuSim_Record), all its emitters, gases and water surfaces
    /// together, for a host to size its device's frame by
    /// (mrhiDeviceBudgets' frameCommandBytes, 1 MiB by default, past which
    /// mvfxGpuSim_Record fails). Maul RHI gives a pass its commands in
    /// pieces of 4 KiB. The total is a piece for each pass that
    /// mvfxGpuSim_GetEmitterPasses, mvfxGpuSim_GetGasPasses,
    /// mvfxGpuSim_GetWaterPasses and mvfxGpuSim_GetCoverPasses count, and
    /// more for the pass of rigid bodies that meet each other: up to 12 KiB
    /// at 4 substeps, 24 KiB at 8 and 84 KiB at 32, however few the bodies,
    /// and more past 4,096 of them. A frame of an effect
    /// with a liquid gas takes them once for each step it splits into
    /// (mvfxInstance_GetPlanSteps).
    ///
    /// The passes that other calls add in the frame come beside it, 4 KiB
    /// each: a record or sprite call adds 2, or 11 when it sorts; a ribbon
    /// or tube call up to 13; plexus lines up to 4; sheets 3; lights 4; a
    /// gas's or a water surface's read or samples 2; a gas's surface mesh 6.
    ///
    /// @param sim       The simulation.
    /// @param bytesOut  Receives the bytes; 0 on failure.
    /// @return `mvfx_success`; `mvfx_errorInvalid` for a NULL argument.
    /// @par Thread safety
    /// Safe from any thread.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxGpuSim_GetCommandBytes(const mvfxGpuSim* sim,
                                                                      int64_t* bytesOut);

// A gas's statistics record, 32-bit words, which its step writes: whether
// it holds anything at the step's end (a scalar past MVFX_GAS_EMPTY, or for
// a liquid gas a particle of its emitter's, 1 or 0) and that end's tick
// (two words, the low first); a liquid gas's fastest particle's squared
// speed then (a binary32's bits), which mvfxGpuSim_ReportGas hands over.
#define MVFX_GPU_GAS_HOLDS            0
#define MVFX_GPU_GAS_TICK             1
#define MVFX_GPU_GAS_FASTEST          3
#define MVFX_GPU_GAS_STATISTICS_WORDS 4

    // A gas's buffers a host reads: its statistics record.
    typedef struct mvfxGpuGas
    {
        mrhiBufferId statistics;
    } mvfxGpuGas;

    /// Returns a gas's buffers, whose statistics record the host reads back
    /// any frames after a step, as an emitter's.
    ///
    /// @param sim     The simulation.
    /// @param gas     The gas's index in its effect.
    /// @param gasOut  Receives the buffers; zeroed on failure.
    /// @return `mvfx_success`; `mvfx_errorInvalid` for a NULL argument or a
    ///         gas out of range.
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxGpuSim_GetGas(const mvfxGpuSim* sim, int32_t gas,
                                                             mvfxGpuGas* gasOut);

    /// Hands a gas's statistics record, read back from its buffer any
    /// frames after its step, to the planned instance
    /// (mvfxInstance_SetGasHolds): whether it held anything at that step's
    /// end, which decides when a stopped instance finishes; for a liquid
    /// gas its fastest particle's speed too (mvfxInstance_SetLiquidSpeed),
    /// which splits its next steps. A host that never reports leaves a
    /// stopped instance running, and a liquid gas's steps split into the
    /// most substeps while a particle lives.
    ///
    /// @param sim      The simulation.
    /// @param context  The context the simulation was made in.
    /// @param gas      The gas's index in its effect.
    /// @param record   The record, MVFX_GPU_GAS_STATISTICS_WORDS words.
    /// @return `mvfx_success`; `mvfx_errorInvalid` for a NULL argument, a
    ///         context not the simulation's or a gas out of range; else
    ///         what mvfxInstance_SetGasHolds returns for the record's tick
    ///         and holds, then for a liquid gas what
    ///         mvfxInstance_SetLiquidSpeed returns for its speed.
    /// @par Thread safety
    /// Safe from any thread; the context and the device are used by one
    /// thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxGpuSim_ReportGas(const mvfxGpuSim* sim,
                                                                mvfxContext* context, int32_t gas,
                                                                const uint32_t* record);

    /// Returns the passes a water surface's step adds at most
    /// (mvfxGpuSim_AddPasses), for a host to size its device's frame by:
    /// for waves, one writing its numbers, one summing what its coupled
    /// emitters' crossings sink, one sinking the host's pushes and the
    /// crossings, one a substep (at most MVFX_MAX_WATER_SUBSTEPS) and one
    /// settling it, 68 in all; for shallow water, one writing its numbers,
    /// one for its ground, fill and sources, one for the host's pushes and
    /// the crossings, three a substep and one settling it, 196 in all. A
    /// frame of an effect with a liquid gas takes them
    /// once for each step it splits into (mvfxInstance_GetPlanSteps), at
    /// most MVFX_MAX_PLAN_STEPS.
    ///
    /// @param sim    The simulation.
    /// @param water  The surface's index in its effect.
    /// @return The passes; 0 for a NULL simulation or a surface out of
    ///         range.
    /// @par Thread safety
    /// Safe from any thread.
    MVFX_RHI_API int32_t mvfxGpuSim_GetWaterPasses(const mvfxGpuSim* sim, int32_t water);

    // Where a cover's map goes (mvfxGpuSim_AddCoverMap): the cover, and two
    // storage buffers of the frame open. `cells` takes size x size words from
    // byte cellsOffset, a multiple of 4: a cell's depth and its depth times
    // the body's mean distance, two half floats, the depth in the low bits,
    // as mvfxInstance_ReadCover writes them as float16. `entry`, another
    // buffer, takes MVFX_GPU_COVER_ENTRY_BYTES from byte entryOffset, a
    // multiple of 16, so that maps of many bodies lie in one buffer and their
    // entries in another. An entry is four times four binary32 values, as
    // mvfxCoverInfo tells them: the corner less `origin` and 1 (0 for a map
    // that holds no body, whose cells and places are 0); edgeX and the cells
    // a side; edgeY and 0; away and 0.
    typedef struct mvfxGpuCoverMapDef
    {
        uint32_t cookie;
        int32_t cover;
        mrhiResourceId cells;
        uint64_t cellsOffset;
        mrhiResourceId entry;
        uint64_t entryOffset;
        // The place in the world the corner is told from: near the view, so
        // that binary32 holds it.
        double origin[3];
    } mvfxGpuCoverMapDef;

// The cookie of a cover map def, which its default sets and
// mvfxGpuSim_AddCoverMap checks.
#define MVFX_GPU_COVER_MAP_DEF_COOKIE 0x6D76636Du

// The bytes of a cover map's entry.
#define MVFX_GPU_COVER_ENTRY_BYTES 64

    /// Returns the default cover map def: cover 0, told from the world's
    /// origin, no buffers yet.
    ///
    /// @return The def, with a valid cookie.
    /// @par Thread safety
    /// Safe from any thread.
    MVFX_RHI_API mvfxGpuCoverMapDef mvfxDefaultGpuCoverMapDef(void);

    /// Adds the passes writing what a cover's whole body leaves of the light
    /// behind it, for its shadow on the ground, into buffers of the frame
    /// the host builds: a transfer pass and a compute pass, after the
    /// step's passes of the frame (mvfxGpuSim_AddPasses) or, without them,
    /// reading the map the last recorded step left (a map of no body before
    /// one). mvfxGpuSim_Record records them, and the next
    /// mvfxGpuSim_AddPasses lets go of those of a frame the host dropped.
    /// Once a cover a frame. Nothing past the cells and the entry is
    /// touched; the buffers must hold them.
    ///
    /// @param sim  The simulation.
    /// @param def  Where the map goes, from mvfxDefaultGpuCoverMapDef.
    /// @return `mvfx_success`; `mvfx_errorInvalid` for a NULL argument, a
    ///         def without its cookie, a cover out of range, an offset not a
    ///         multiple of 4 (of 16 for the entry's), a null buffer, one
    ///         buffer for both, or an origin past 2^52;
    ///         `mvfx_errorLimit` for a cover written already this frame;
    ///         `mvfx_errorState` when the device refuses a pass or an
    ///         import (no frame open); `mvfx_errorBusy` while it is
    ///         destroyed (a call from its allocator).
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxGpuSim_AddCoverMap(mvfxGpuSim* sim,
                                                                  const mvfxGpuCoverMapDef* def);

    /// Returns the passes an effect's covers add at most to a frame
    /// (mvfxGpuSim_AddPasses), all of them together and once however many
    /// steps the frame splits into: one writing their numbers, one emptying
    /// the maps, one taking the particles' discs, one fitting the maps about
    /// them, one drawing, one summing the slices and one reading each
    /// particle's depth, 7 in all.
    ///
    /// @param sim  The simulation.
    /// @return The passes; 0 for a NULL simulation or one without covers.
    /// @par Thread safety
    /// Safe from any thread.
    MVFX_RHI_API int32_t mvfxGpuSim_GetCoverPasses(const mvfxGpuSim* sim);

// A water surface's statistics record, 32-bit words, which its step
// writes: whether it moves at the step's end (1 or 0) and that end's tick
// (two words, the low first); shallow water's fastest speed then (a
// binary32's bits, 0 for waves), which mvfxGpuSim_ReportWater hands over;
// its reach, the largest displacement's size (a binary32's bits); shallow
// water's faces its bound held over the step's substeps, and the volume
// the particles poured in the step, in the world's lengths cubed (a
// binary32's bits), both 0 for waves.
#define MVFX_GPU_WATER_HOLDS            0
#define MVFX_GPU_WATER_TICK             1
#define MVFX_GPU_WATER_SPEED            3
#define MVFX_GPU_WATER_REACH            4
#define MVFX_GPU_WATER_FACES_HELD       5
#define MVFX_GPU_WATER_POURED           6
#define MVFX_GPU_WATER_STATISTICS_WORDS 7

    // A water surface's buffers a host reads: its statistics record.
    typedef struct mvfxGpuWater
    {
        mrhiBufferId statistics;
    } mvfxGpuWater;

    /// Returns a water surface's buffers, whose statistics record the host
    /// reads back any frames after a step, as a gas's.
    ///
    /// @param sim       The simulation.
    /// @param water     The surface's index in its effect.
    /// @param waterOut  Receives the buffers; zeroed on failure.
    /// @return `mvfx_success`; `mvfx_errorInvalid` for a NULL argument or a
    ///         surface out of range.
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxGpuSim_GetWater(const mvfxGpuSim* sim, int32_t water,
                                                               mvfxGpuWater* waterOut);

    /// Hands a water surface's statistics record, read back from its buffer
    /// any frames after its step, to the planned instance
    /// (mvfxInstance_SetWaterHolds): whether it moved at that step's end,
    /// which decides when a stopped instance finishes; its reach, held
    /// faces and poured volume (mvfxInstance_SetWaterCounts), which its
    /// bounds and mvfxInstance_GetWaterInfo take; for shallow water its
    /// fastest speed too (mvfxInstance_SetWaterSpeed), from which its next
    /// steps count their substeps. A host that never reports leaves a
    /// stopped instance running, its bounds at its start's reach, and
    /// shallow water's steps in the most substeps.
    ///
    /// @param sim      The simulation.
    /// @param context  The context the simulation was made in.
    /// @param water    The surface's index in its effect.
    /// @param record   The record, MVFX_GPU_WATER_STATISTICS_WORDS words.
    /// @return `mvfx_success`; `mvfx_errorInvalid` for a NULL argument, a
    ///         context not the simulation's or a surface out of range; else
    ///         what mvfxInstance_SetWaterHolds returns for the record's
    ///         tick and holds, then what mvfxInstance_SetWaterCounts
    ///         returns for its counts, then for shallow water what
    ///         mvfxInstance_SetWaterSpeed returns for its speed.
    /// @par Thread safety
    /// Safe from any thread; the context and the device are used by one
    /// thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxGpuSim_ReportWater(const mvfxGpuSim* sim,
                                                                  mvfxContext* context,
                                                                  int32_t water,
                                                                  const uint32_t* record);

// The most reads of a water surface a frame (mvfxGpuSim_AddWaterRead).
#define MVFX_GPU_WATER_READS 4

    // Where a water surface's field goes (mvfxGpuSim_AddWaterRead): the
    // surface, the read (mvfxInstance_ReadWater's), and a storage buffer of
    // the frame open, from a byte that is a multiple of 4, bytes long from
    // there: at least the read's last value's end.
    typedef struct mvfxGpuWaterReadDef
    {
        uint32_t cookie;
        int32_t water;
        mvfxWaterRead read;
        mrhiResourceId target;
        uint64_t offset;
        uint64_t bytes;
    } mvfxGpuWaterReadDef;

// The cookie of a water read def, which its default sets and
// mvfxGpuSim_AddWaterRead checks.
#define MVFX_GPU_WATER_READ_DEF_COOKIE 0x6D767772u

    /// Returns the default water read def: surface 0, its height as float32
    /// over one cell, no buffer yet.
    ///
    /// @return The def, with a valid cookie.
    /// @par Thread safety
    /// Safe from any thread.
    MVFX_RHI_API mvfxGpuWaterReadDef mvfxDefaultGpuWaterReadDef(void);

    /// Adds the passes writing a water surface's field into a buffer to the
    /// frame the host builds, as mvfxInstance_ReadWater writes it on the
    /// CPU path (bytes of the buffer between the values, a pitch's padding,
    /// kept): a transfer pass and a compute pass, after the step's passes
    /// of the frame (mvfxGpuSim_AddPasses) or, without them, reading the
    /// fields the last recorded step left. mvfxGpuSim_Record records them,
    /// and the next mvfxGpuSim_AddPasses lets go of those of a frame the
    /// host dropped. At most MVFX_GPU_WATER_READS a surface a frame.
    ///
    /// @param sim  The simulation.
    /// @param def  Where the field goes, from mvfxDefaultGpuWaterReadDef.
    /// @return `mvfx_success`; `mvfx_errorInvalid` for a NULL argument, a
    ///         def without its cookie, a surface out of range, a read out
    ///         of range for the surface (its field, format, box, range or
    ///         pitch, as mvfxInstance_ReadWater checks them), an offset not
    ///         a multiple of 4, a null buffer or bytes too few;
    ///         `mvfx_errorLimit` past MVFX_GPU_WATER_READS for the surface
    ///         this frame; `mvfx_errorState` when the device refuses a pass
    ///         or an import (no frame open); `mvfx_errorBusy` while it is
    ///         destroyed (a call from its allocator).
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxGpuSim_AddWaterRead(mvfxGpuSim* sim,
                                                                   const mvfxGpuWaterReadDef* def);

// The most sample queries of a water surface a frame
// (mvfxGpuSim_AddWaterSamples), and the most points a query takes.
#define MVFX_GPU_WATER_SAMPLES 4
#define MVFX_GPU_SAMPLE_POINTS (1 << 20)

// A water surface's sample on the device, 32-bit words, as
// mvfxInstance_SampleWater gives it in mvfxWaterSample: the surface over
// the point (a place in the world less the query's origin, three
// binary32), its unit normal and its velocity in the world (three
// binary32 each), and whether the point is over the grid (1 or 0).
#define MVFX_GPU_WATER_SAMPLE_WORDS 10

    // A query of a water surface's samples (mvfxGpuSim_AddWaterSamples).
    // Build it with mvfxDefaultGpuWaterSamplesDef.
    typedef struct mvfxGpuWaterSamplesDef
    {
        uint32_t cookie;
        // The surface's index in its effect.
        int32_t water;
        // The place in the world the points and the samples are given
        // from, each coordinate at most 2^52 in size: binary32 holds
        // places near it.
        double origin[3];
        // count points, from 0 to MVFX_GPU_SAMPLE_POINTS, each three
        // binary32 (x, y, z, the world less origin), in a storage buffer
        // of the frame open from a byte that is a multiple of 4,
        // pointBytes long from there (at least 12 a point).
        mrhiResourceId points;
        uint64_t pointOffset;
        uint64_t pointBytes;
        int64_t count;
        // The samples' storage buffer of the frame open, not the points',
        // from a byte that is a multiple of 4, bytes long from there (at
        // least MVFX_GPU_WATER_SAMPLE_WORDS words a point).
        mrhiResourceId target;
        uint64_t offset;
        uint64_t bytes;
    } mvfxGpuWaterSamplesDef;

// The cookie of a water samples def, which its default sets and
// mvfxGpuSim_AddWaterSamples checks.
#define MVFX_GPU_WATER_SAMPLES_DEF_COOKIE 0x6D767773u

    /// Returns the default water samples def: surface 0, the world's
    /// origin, no points or buffers yet.
    ///
    /// @return The def, with a valid cookie.
    /// @par Thread safety
    /// Safe from any thread.
    MVFX_RHI_API mvfxGpuWaterSamplesDef mvfxDefaultGpuWaterSamplesDef(void);

    /// Adds the passes sampling a water surface at a host's points to the
    /// frame the host builds, as mvfxInstance_SampleWater samples it on the
    /// CPU path, a planned instance's surface being its simulation's: a
    /// transfer pass and a compute pass, after the step's passes of the
    /// frame (mvfxGpuSim_AddPasses) or, without them, from the fields the
    /// last recorded step left, where the surface stands now
    /// (mvfxInstance_GetWaterInfo). The host reads the samples back when
    /// its frame is done, a frame or more later, as any query of a GPU's
    /// water. mvfxGpuSim_Record records the passes, and the next
    /// mvfxGpuSim_AddPasses lets go of those of a frame the host dropped.
    /// At most MVFX_GPU_WATER_SAMPLES a surface a frame.
    ///
    /// @param sim  The simulation.
    /// @param def  The query, from mvfxDefaultGpuWaterSamplesDef.
    /// @return `mvfx_success`; `mvfx_errorInvalid` for a NULL argument, a
    ///         def without its cookie, a surface out of range, an origin
    ///         out of range or not finite, a count out of range, a null
    ///         buffer, the points' and the samples' one buffer, an offset
    ///         not a multiple of 4 or bytes too few; `mvfx_errorLimit` past
    ///         MVFX_GPU_WATER_SAMPLES for the surface this frame;
    ///         `mvfx_errorState` when the device refuses a pass or an
    ///         import (no frame open); `mvfx_errorBusy` while it is
    ///         destroyed (a call from its allocator).
    /// @par Thread safety
    /// Safe from any thread; the context and the device are used by one
    /// thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult
    mvfxGpuSim_AddWaterSamples(mvfxGpuSim* sim, const mvfxGpuWaterSamplesDef* def);

// The most sample queries of a gas a frame (mvfxGpuSim_AddGasSamples).
#define MVFX_GPU_GAS_SAMPLES 4

    // A query of a gas's field at points (mvfxGpuSim_AddGasSamples), a
    // binary32 sample a point. Build it with mvfxDefaultGpuGasSamplesDef.
    typedef struct mvfxGpuGasSamplesDef
    {
        uint32_t cookie;
        // The gas's index in its effect, and its field (a surface's one,
        // mvfx_gasDistance).
        int32_t gas;
        mvfxGasField field;
        // The place in the world the points are given from, each
        // coordinate at most 2^52 in size: binary32 holds places near it.
        double origin[3];
        // count points, from 0 to MVFX_GPU_SAMPLE_POINTS, each three
        // binary32 (x, y, z, the world less origin), in a storage buffer
        // of the frame open from a byte that is a multiple of 4,
        // pointBytes long from there (at least 12 a point).
        mrhiResourceId points;
        uint64_t pointOffset;
        uint64_t pointBytes;
        int64_t count;
        // The samples' storage buffer of the frame open, not the points',
        // from a byte that is a multiple of 4, bytes long from there (at
        // least 4 a point).
        mrhiResourceId target;
        uint64_t offset;
        uint64_t bytes;
    } mvfxGpuGasSamplesDef;

// The cookie of a gas samples def, which its default sets and
// mvfxGpuSim_AddGasSamples checks.
#define MVFX_GPU_GAS_SAMPLES_DEF_COOKIE 0x6D766773u

    /// Returns the default gas samples def: gas 0, its density, the
    /// world's origin, no points or buffers yet.
    ///
    /// @return The def, with a valid cookie.
    /// @par Thread safety
    /// Safe from any thread.
    MVFX_RHI_API mvfxGpuGasSamplesDef mvfxDefaultGpuGasSamplesDef(void);

    /// Adds the passes sampling a gas's field at a host's points to the
    /// frame the host builds, as mvfxInstance_SampleGas samples it on the
    /// CPU path, a planned instance's gas being its simulation's: a
    /// transfer pass and a compute pass, after the step's passes of the
    /// frame (mvfxGpuSim_AddPasses) or, without them, from the fields the
    /// last recorded step left, where the gas stands now
    /// (mvfxInstance_GetGasInfo). The host reads the samples back when its
    /// frame is done, a frame or more later. mvfxGpuSim_Record records the
    /// passes, and the next mvfxGpuSim_AddPasses lets go of those of a
    /// frame the host dropped. At most MVFX_GPU_GAS_SAMPLES a gas a frame.
    ///
    /// @param sim  The simulation.
    /// @param def  The query, from mvfxDefaultGpuGasSamplesDef.
    /// @return `mvfx_success`; `mvfx_errorInvalid` for a NULL argument, a
    ///         def without its cookie, a gas out of range, a field not the
    ///         gas's, an origin out of range or not finite, a count out of
    ///         range, a null buffer, the points' and the samples' one
    ///         buffer, an offset not a multiple of 4 or bytes too few;
    ///         `mvfx_errorLimit` past MVFX_GPU_GAS_SAMPLES for the gas this
    ///         frame; `mvfx_errorState` when the device refuses a pass or
    ///         an import (no frame open); `mvfx_errorBusy` while it is
    ///         destroyed (a call from its allocator).
    /// @par Thread safety
    /// Safe from any thread; the context and the device are used by one
    /// thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult
    mvfxGpuSim_AddGasSamples(mvfxGpuSim* sim, const mvfxGpuGasSamplesDef* def);

// The most meshes of a surface gas a frame (mvfxGpuSim_AddSurfaceMesh),
// and a mesh's counts, 32-bit words: the vertices and indices there are,
// as mvfxInstance_WriteSurfaceMesh counts them, then those written.
#define MVFX_GPU_SURFACE_MESHES      2
#define MVFX_GPU_SURFACE_MESH_COUNTS 4

    // Where a surface gas's mesh goes (mvfxGpuSim_AddSurfaceMesh). Build it
    // with mvfxDefaultGpuSurfaceMeshDef.
    typedef struct mvfxGpuSurfaceMeshDef
    {
        uint32_t cookie;
        // The surface gas's index in its effect, and the distance meshed (0
        // for its surface), finite.
        int32_t gas;
        float level;
        // The place in the world positions are given from, each coordinate
        // at most 2^52 in size.
        double origin[3];
        // Storage buffers of the frame open, each from a byte that is a
        // multiple of 4 (one buffer may serve several at offsets apart):
        // the positions (three binary32 a vertex) and optionally the unit
        // normals (a null id for none), at most vertexCapacity of each, and
        // the 32-bit indices (from 0 at the first vertex), at most
        // indexCapacity.
        mrhiResourceId positions;
        uint64_t positionOffset;
        mrhiResourceId normals;
        uint64_t normalOffset;
        int64_t vertexCapacity;
        mrhiResourceId indices;
        uint64_t indexOffset;
        int64_t indexCapacity;
        // Optionally a storage buffer of the frame and a byte (a multiple
        // of 4) the counts go to, MVFX_GPU_SURFACE_MESH_COUNTS words; a
        // null id for none.
        mrhiResourceId counts;
        uint64_t countsOffset;
    } mvfxGpuSurfaceMeshDef;

// The cookie of a surface mesh def, which its default sets and
// mvfxGpuSim_AddSurfaceMesh checks.
#define MVFX_GPU_SURFACE_MESH_DEF_COOKIE 0x6D76736Du

    /// Returns the default surface mesh def: gas 0, level 0, the world's
    /// origin, no buffers yet.
    ///
    /// @return The def, with a valid cookie.
    /// @par Thread safety
    /// Safe from any thread.
    MVFX_RHI_API mvfxGpuSurfaceMeshDef mvfxDefaultGpuSurfaceMeshDef(void);

    /// Adds the passes meshing a surface gas to the frame the host builds,
    /// as mvfxInstance_WriteSurfaceMesh meshes it on the CPU path, a planned
    /// instance's surface being its simulation's: the same vertices in the
    /// same order (positions and normals within a relative 1e-4 of the CPU
    /// path's from the same distances), the same indices, the first
    /// primitives that fit both buffers written. Every choice of the walk
    /// is the CPU path's on every device, save that a device may flush a
    /// product below binary32's normal range to zero, which could change a
    /// face's choice only for distances within about 1e-19 of the level. A
    /// transfer pass and five compute passes (MVFX_GPU_SURFACE_MESHES at
    /// most a surface a frame), after the step's passes of the frame
    /// (mvfxGpuSim_AddPasses) or, without them, from the field the last
    /// recorded step left, where the surface stands now
    /// (mvfxInstance_GetGasInfo). mvfxGpuSim_Record records them, and the
    /// next mvfxGpuSim_AddPasses lets go of those of a frame the host
    /// dropped.
    ///
    /// @param sim  The simulation.
    /// @param def  Where the mesh goes, from mvfxDefaultGpuSurfaceMeshDef.
    /// @return `mvfx_success`; `mvfx_errorInvalid` for a NULL argument, a
    ///         def without its cookie, a gas out of range or not a surface,
    ///         a level not finite, an origin out of range or not finite, a
    ///         null positions or indices buffer, a negative capacity, an
    ///         offset not a multiple of 4 or one whose buffer's words would
    ///         pass 2^32; `mvfx_errorLimit` past MVFX_GPU_SURFACE_MESHES
    ///         for the surface this frame; `mvfx_errorState` when the
    ///         device refuses a pass or an import (no frame open);
    ///         `mvfx_errorBusy` while it is destroyed (a call from its
    ///         allocator).
    /// @par Thread safety
    /// Safe from any thread; the context and the device are used by one
    /// thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult
    mvfxGpuSim_AddSurfaceMesh(mvfxGpuSim* sim, const mvfxGpuSurfaceMeshDef* def);

// The counts a ribbon pass writes, 32-bit words: the points and the
// ribbons there are, as mvfxInstance_WriteRibbons counts them, and the
// points and the ribbons written (for strips, mvfxGpuSim_AddRibbonExpansion,
// the vertices and the indices). What is left out is the difference, the
// room a host lacks.
#define MVFX_GPU_RIBBON_COUNTS 4

    // Where an emitter's ribbons go (mvfxGpuSim_AddRibbons). Build it with
    // mvfxDefaultGpuRibbonsDef.
    typedef struct mvfxGpuRibbonsDef
    {
        uint32_t cookie;
        // The emitter, and the layout its points take: a stride that is a
        // multiple of 4 bytes, no neighbor field.
        int32_t emitter;
        mvfxLayoutId layout;
        // The view positions are made relative to (its origin) and ribbons
        // face (its eye): each coordinate of the origin and the eye at most
        // 2^52 in size, the directions finite.
        mvfxView view;
        // A storage buffer of the frame open the points go into, from a
        // byte that is a multiple of 4, at most pointCapacity of them.
        mrhiResourceId points;
        uint64_t pointOffset;
        int64_t pointCapacity;
        // A storage buffer of the frame the list of the ribbons written
        // goes into, from a byte that is a multiple of 4, at most
        // ribbonCapacity of them, each as an mvfxRibbon on a little-endian
        // host (its first point as two 32-bit words, low first, its points,
        // its id).
        mrhiResourceId ribbons;
        uint64_t ribbonOffset;
        int64_t ribbonCapacity;
        // Optionally a storage buffer of the frame and a byte (a multiple
        // of 4) the counts go to, MVFX_GPU_RIBBON_COUNTS words; a null id
        // for none.
        mrhiResourceId counts;
        uint64_t countsOffset;
    } mvfxGpuRibbonsDef;

// The cookie of a ribbons def, which its default sets and
// mvfxGpuSim_AddRibbons checks.
#define MVFX_GPU_RIBBONS_DEF_COOKIE 0x6D767262u

    /// Returns the default ribbons def: emitter 0, no buffer yet.
    ///
    /// @return The def, with a valid cookie.
    /// @par Thread safety
    /// Safe from any thread.
    MVFX_RHI_API mvfxGpuRibbonsDef mvfxDefaultGpuRibbonsDef(void);

    /// Adds the passes writing an emitter's ribbons to the frame the host
    /// builds, as mvfxInstance_WriteRibbons writes them on the CPU path: a
    /// transfer pass, a keys pass, 8 radix passes, for ribbons of more
    /// pieces than one a pass cutting each segment into its pieces, a pass
    /// in one workgroup finding the chains and one writing their points.
    /// Its live particles
    /// are chained by ribbon id, oldest first, in the ids' order; each
    /// chain of two or more points is a ribbon, and those that fit whole
    /// after the ones before are written, none after the first that does
    /// not. What a host may rely on: the chains, the counts, the list and
    /// each point's particle are the CPU path's; a point's length along
    /// its ribbon, coordinate along, frame and the values read at them are
    /// summed and turned in binary32, within a relative 1e-4 of what the
    /// CPU path's binary64 makes of the same particles (the paths'
    /// particles differ within their own tolerance, and a point's frame
    /// turns with that over its neighbours' distance, a side and a face
    /// normal more as the tangent nears the direction faced across, by
    /// the sine between them). A segment's pieces are decided by the
    /// bend's cosine in binary32: one whose cosine lies within its
    /// rounding of a limit may be cut into a count one apart, the points
    /// after it in the chain moved by that. The passes come where a record
    /// pass's would (mvfxGpuSim_AddRecords), and count among its
    /// MVFX_GPU_RECORD_PASSES an emitter a frame. An emitter without
    /// particles at the instance's quality level, or not drawn as ribbons,
    /// writes no point; its counts, if asked for, are 0. A pinned head ends
    /// the current ribbon as the plan read now gives it
    /// (mvfxEmitterPlan.ribbonHead), the youngest particle's values at its
    /// place.
    ///
    /// @param sim  The simulation.
    /// @param def  Where the ribbons go, from mvfxDefaultGpuRibbonsDef.
    /// @return `mvfx_success`; `mvfx_errorInvalid` for a NULL argument, a
    ///         def without its cookie, an emitter out of range, a layout
    ///         whose stride is not a multiple of 4 or with a neighbor
    ///         field, an offset not a multiple of 4, a negative capacity, a
    ///         null points or ribbons buffer, or a view whose origin or eye
    ///         is out of range or whose directions are not finite;
    ///         `mvfx_errorStale` for a layout or an instance that is gone;
    ///         `mvfx_errorLimit` past MVFX_GPU_RECORD_PASSES for the
    ///         emitter this frame; `mvfx_errorState` when the device
    ///         refuses a pass or an import (no frame open);
    ///         `mvfx_errorBusy` while it is destroyed (a call from its
    ///         allocator).
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxGpuSim_AddRibbons(mvfxGpuSim* sim,
                                                                 const mvfxGpuRibbonsDef* def);

    // Where an emitter's ribbons expanded go (mvfxGpuSim_AddRibbonExpansion).
    // Build it with mvfxDefaultGpuExpandDef.
    typedef struct mvfxGpuExpandDef
    {
        uint32_t cookie;
        // The emitter, the vertices' layout (as a ribbons def's) and the
        // view.
        int32_t emitter;
        mvfxLayoutId layout;
        mvfxView view;
        // A storage buffer of the frame open the vertices go into, from a
        // byte that is a multiple of 4, at most vertexCapacity of them.
        mrhiResourceId vertices;
        uint64_t vertexOffset;
        int64_t vertexCapacity;
        // A storage buffer of the frame the 32-bit indices go into (from 0
        // at the first vertex), from a byte that is a multiple of 4, at
        // most indexCapacity of them.
        mrhiResourceId indices;
        uint64_t indexOffset;
        int64_t indexCapacity;
        // Optionally a storage buffer of the frame and a byte (a multiple
        // of 4) the counts go to, MVFX_GPU_RIBBON_COUNTS words; a null id
        // for none.
        mrhiResourceId counts;
        uint64_t countsOffset;
        // For mvfxGpuSim_AddTubeExpansion, the tubes' sides (0 for strips, else
        // 3 to MVFX_MAX_TUBE_SIDES) and whether their ends are capped.
        mvfxTubeShape tube;
    } mvfxGpuExpandDef;

// The cookie of an expand def, which its default sets and the expanding
// calls check.
#define MVFX_GPU_EXPAND_DEF_COOKIE 0x6D767265u

    /// Returns the default expand def: emitter 0, no buffer yet.
    ///
    /// @return The def, with a valid cookie.
    /// @par Thread safety
    /// Safe from any thread.
    MVFX_RHI_API mvfxGpuExpandDef mvfxDefaultGpuExpandDef(void);

    /// Adds the passes expanding an emitter's ribbons into triangle strips
    /// to the frame the host builds, as mvfxInstance_ExpandRibbons expands
    /// them on the CPU path: the passes of mvfxGpuSim_AddRibbons, each
    /// point two vertices across its width along its side (corner 0 on the
    /// side's back, 1 on it, the coordinate along as the corner's first),
    /// each segment six indices. Ribbons are taken whole while both
    /// buffers hold them; the counts are the vertices and indices there
    /// are and those written. What a host may rely on, where the passes
    /// come and what they count among: as mvfxGpuSim_AddRibbons.
    ///
    /// @param sim  The simulation.
    /// @param def  Where the strips go, from mvfxDefaultGpuExpandDef.
    /// @return `mvfx_success`; `mvfx_errorInvalid` for a NULL argument, a
    ///         def without its cookie, or a def mvfxGpuSim_AddRibbons
    ///         refuses as invalid read with its vertices as points and its
    ///         indices as the list; else as mvfxGpuSim_AddRibbons.
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult
    mvfxGpuSim_AddRibbonExpansion(mvfxGpuSim* sim, const mvfxGpuExpandDef* def);

    /// Adds the passes expanding an emitter's ribbons into tubes to the
    /// frame the host builds, as mvfxInstance_ExpandTubes expands them on
    /// the CPU path: the passes of mvfxGpuSim_AddRibbons, each point a
    /// ring of the def's sides + 1 vertices at half its width about it,
    /// turned along the ribbon by rotation-minimizing frames carried point
    /// to point (an invocation a ribbon), each segment sides quads, with
    /// caps a center and a ring at either end and their triangles. Ribbons
    /// are taken whole while both buffers hold them; the counts are the
    /// vertices and indices there are and those written. A frame is
    /// carried in binary32, so a ring's turn about its tangent may differ
    /// from the CPU path's by what binary32 gathers along the ribbon. What
    /// a host may rely on otherwise, where the passes come and what they
    /// count among: as mvfxGpuSim_AddRibbons; with 0 sides, as
    /// mvfxGpuSim_AddRibbonExpansion.
    ///
    /// @param sim  The simulation.
    /// @param def  Where the tubes go, from mvfxDefaultGpuExpandDef, with
    ///             its tube's sides and caps.
    /// @return As mvfxGpuSim_AddRibbonExpansion; `mvfx_errorInvalid` too for
    ///         fewer than 3 sides, `mvfx_errorLimit` for more than
    ///         MVFX_MAX_TUBE_SIDES.
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxGpuSim_AddTubeExpansion(mvfxGpuSim* sim,
                                                                       const mvfxGpuExpandDef* def);

    /// Adds the passes writing an emitter's plexus links of the last
    /// recorded step to the frame the host builds, as two-point ribbons,
    /// as mvfxInstance_WritePlexus writes them on the CPU path: a transfer
    /// pass, a pass in one workgroup taking the links and one writing
    /// their points. Each link the step wrote (mvfxGpuParticles.links, in
    /// their order) is a ribbon of its two particles' records, owner
    /// first, straight, the coordinate along 0 and 1, facing the eye, of
    /// the plexus width, its id the link's index; with the plexus fade its
    /// alpha is times one less its length over the distance (a sqrt and a
    /// division in binary32, within a relative 1e-4 of the CPU path's).
    /// The links that fit whole are written, none after the first that
    /// does not. What a host may rely on otherwise, where the passes come
    /// and what they count among: as mvfxGpuSim_AddRibbons. An emitter
    /// without particles at the instance's quality level, or without
    /// plexus links, writes no point; its counts, if asked for, are 0.
    ///
    /// @param sim  The simulation.
    /// @param def  Where the links go, from mvfxDefaultGpuRibbonsDef.
    /// @return As mvfxGpuSim_AddRibbons.
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxGpuSim_AddPlexus(mvfxGpuSim* sim,
                                                                const mvfxGpuRibbonsDef* def);

    /// Adds the passes expanding an emitter's plexus links into triangle
    /// strips, as mvfxInstance_ExpandPlexus expands them on the CPU path:
    /// the passes of mvfxGpuSim_AddPlexus, each link four vertices and six
    /// indices, as mvfxGpuSim_AddRibbonExpansion expands a ribbon. The def's
    /// tube is not read.
    ///
    /// @param sim  The simulation.
    /// @param def  Where the strips go, from mvfxDefaultGpuExpandDef.
    /// @return As mvfxGpuSim_AddRibbonExpansion.
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult
    mvfxGpuSim_AddPlexusExpansion(mvfxGpuSim* sim, const mvfxGpuExpandDef* def);

    /// Adds the passes expanding an emitter's particles into quads to the
    /// frame the host builds, as mvfxInstance_ExpandSprites expands them on
    /// the CPU path: four vertices a particle (left bottom, right bottom,
    /// left top, right top, at the corners' places with their corner
    /// fields) and six indices, in the order its records take, each quad
    /// turned as its sprite def's billboard says (the view's eye, forward
    /// and up its axes'). The first quads that fit both buffers are
    /// written; the counts are the strips': the vertices and indices there
    /// are (four and six a live particle) and those written. A transfer
    /// pass and a compute pass, 9
    /// more for a sort by place; a record pass of the emitter's
    /// (MVFX_GPU_RECORD_PASSES), the same frames and order as
    /// mvfxGpuSim_AddRecords. The def's tube is not read. An emitter
    /// without particles at the instance's quality level writes none; its
    /// counts, if asked for, are 0.
    ///
    /// @param sim  The simulation.
    /// @param def  Where the quads go, from mvfxDefaultGpuExpandDef.
    /// @return As mvfxGpuSim_AddRibbonExpansion.
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult
    mvfxGpuSim_AddSpriteExpansion(mvfxGpuSim* sim, const mvfxGpuExpandDef* def);

    /// Adds the passes expanding an emitter's sheets (mvfx_unitSheet) into
    /// meshes to the frame the host builds, as mvfxInstance_ExpandSheets
    /// expands them on the CPU path: oldest first, a vertex a point row
    /// after row (its tangent across, side down and face normal from its
    /// neighbouring points in binary32, within a relative 1e-4 of the CPU
    /// path's binary64 from the same places; its corner its place across
    /// and row over the last of each; its ribbon the sheet's index) and six
    /// indices a quad between rows none of whose edges is torn. The first
    /// whole sheets that fit both buffers are written; the counts are the
    /// strips': the vertices and indices there are and those written. A
    /// transfer pass and two compute passes, a record pass of the emitter's
    /// (MVFX_GPU_RECORD_PASSES), the same frames and order as
    /// mvfxGpuSim_AddRecords. The def's tube is not read. An emitter
    /// without particles at the instance's quality level, or of no sheets,
    /// writes none; its counts, if asked for, are 0.
    ///
    /// @param sim  The simulation.
    /// @param def  Where the meshes go, from mvfxDefaultGpuExpandDef.
    /// @return As mvfxGpuSim_AddRibbonExpansion.
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult
    mvfxGpuSim_AddSheetExpansion(mvfxGpuSim* sim, const mvfxGpuExpandDef* def);

    /// Records the passes mvfxGpuSim_AddPasses added, after the frame is
    /// compiled: the plans' bytes written, the kernels dispatched. Nothing
    /// when it added none. The frame must then be submitted: the simulation
    /// goes on from what it recorded, so a frame dropped after this call
    /// leaves the device behind it, its last particles perhaps standing
    /// still. One dropped before it, or refused by mvfxGpuSim_AddPasses,
    /// loses that step's births and motion alone. The bytes are the frame's uploads
    /// (mvfxGpuSim_GetUploadBytes counts them): 2,216 an emitter (its
    /// numbers' 2,144 and its record map's 72; 28 more for one whose
    /// ribbons pin a head), 432 a force, 128 a collider
    /// and 80 a kill rule it has (8,360 at most), 104 more for one that
    /// writes events (its events' values over life: the clock and the
    /// map, all 1,952 at the first step; its counts written and dropped
    /// emptied at the frame's first step), 96 more for a beam (its
    /// curve and noise), and 32 more for one with a neighbor grid (its
    /// clock and the anchor's shift) or 160 for one that steers or has a
    /// pair force (its targets too), and 16 a point of its path (all 752
    /// at the first step); 96 more for one with contacts (its sizes'
    /// clock and map; all 1,952, and its contact numbers' 48, at the
    /// first step), 48 at the first step for one with plexus links
    /// (its plexus numbers), and 96 for units that collide with
    /// themselves (their self-collision numbers); 48 a planned
    /// birth (a plan holds at most twice the emitter's capacity, in units for
    /// an emitter of units), 64 a host's particle, and for units held to
    /// the host's frames 32 a frame and 16 for the frames' numbers; at the
    /// simulation's first step and after a clear, its whole statistics
    /// record's 216 in place of its map's and head's (and of the 8 that
    /// empty the counts of one writing events); 96 more for one coupled
    /// to a water surface (the surface's map and the coupling's numbers);
    /// at the first step, its
    /// sources' 1,664 and the effect's
    /// baked tables its values read (1,032 a curve, 4,096 a gradient, 12 a
    /// vertex of a rigid hull); and the values of each grid its
    /// forces and colliders read (mvfxGridView's bytes)
    /// at the first step, after each change and, for the instance's,
    /// after each move in the room the def keeps; and a mesh shape's mesh
    /// (mvfxMesh_GetGpuBytes) at the first step and after each change of
    /// it or of the mesh bound; 1,124 a surface of waves (its numbers'
    /// 1,104 and its record's 20) and 2,532 one of shallow water (its
    /// numbers' 2,512), its terrain's values (mvfxGridView's bytes) at the
    /// first step and after each change, and 80 a read of it; 1,952 an
    /// emitter in a cover, 240 more for each cover it is in, and 96 a map
    /// written for the ground: which the
    /// device's frameUploadBytes must hold. An emitter whose passes were
    /// left out uploads nothing.
    ///
    /// @param sim  The simulation.
    /// @return `mvfx_success`; `mvfx_errorInvalid` for a NULL simulation;
    ///         `mvfx_errorState` when the device refuses a command, such as
    ///         an upload past the frame's; `mvfx_errorBusy` while it is
    ///         destroyed (a call from its allocator).
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxGpuSim_Record(mvfxGpuSim* sim);

    /// Adds the passes of several simulations to the frame the host builds,
    /// as mvfxGpuSim_AddPasses adds one's, their emitters sharing passes: up
    /// to 16 plain emitters (no neighbors, contacts, plexus, units, liquid,
    /// events or water surface) take each kernel in one pass, where one
    /// simulation after another takes a pass an emitter. Emitters of rigid
    /// bodies are among them, except crowds that meet each other with room
    /// for more than 4,096 contacts (the capacity times maxBodyContacts).
    /// The covers of up to 16 simulations share theirs too.
    /// The particles are the same either way. Many small effects cost far
    /// less so: 20 emitters of 16 rigid boxes that meet each other took an
    /// RTX 5080 9 ms a frame, and 60 stepped one by one. They count less against the device's
    /// framePasses; one call shares passes among a single simulation's emitters too, as
    /// mvfxGpuSim_AddPasses does. The shared passes come before all others
    /// it adds. Record passes and reads are added for each simulation after
    /// it, and all are recorded by one mvfxGpu_RecordSims. Its commands take
    /// at most what mvfxGpuSim_GetCommandBytes gives for each, summed.
    ///
    /// @param gpu         The object the simulations were made with.
    /// @param sims        The simulations, each once; may be NULL for none.
    /// @param count       How many.
    /// @param refusedOut  Receives the index of the simulation that was
    ///                    refused; -1 on success, for arguments that are
    ///                    invalid and while one is destroyed. May be NULL.
    /// @return As mvfxGpuSim_AddPasses, for the first simulation refused,
    ///         the frame then the host's to drop, since the others' passes
    ///         may have been added. A device that refuses a shared pass
    ///         names the simulation whose emitter was the sixteenth of it,
    ///         or the list's last for a pass of fewer. `mvfx_errorInvalid`
    ///         also for a NULL object, a negative count, and a simulation
    ///         that is NULL, named twice or another object's.
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxGpu_AddSimPasses(mvfxGpu* gpu,
                                                                mvfxGpuSim* const* sims,
                                                                int32_t count, int32_t* refusedOut);

    /// Records what mvfxGpu_AddSimPasses added and the passes added for each
    /// simulation after it, as mvfxGpuSim_Record does for one.
    ///
    /// @param gpu    The object the simulations were made with.
    /// @param sims   The same simulations in the same order.
    /// @param count  How many.
    /// @return As mvfxGpuSim_Record; `mvfx_errorInvalid` as
    ///         mvfxGpu_AddSimPasses; `mvfx_errorState` also for another list
    ///         than the passes were added for, where they were shared.
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxGpu_RecordSims(mvfxGpu* gpu, mvfxGpuSim* const* sims,
                                                              int32_t count);

    /// Counts the bytes the last mvfxGpuSim_Record uploaded: its step
    /// passes' as it states them, and its record passes' (1,952 a pass,
    /// lights passes' too, 4 for one of an emitter with no particles or
    /// lights) and ribbon passes' (2,096 a
    /// pass, 16 for one that writes no point), so a host can hold its
    /// frameUploadBytes to what its effects take.
    ///
    /// @param sim       The simulation.
    /// @param bytesOut  Receives the bytes; 0 before a record and on failure.
    /// @return `mvfx_success`; `mvfx_errorInvalid` for a NULL argument.
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxGpuSim_GetUploadBytes(const mvfxGpuSim* sim,
                                                                     int64_t* bytesOut);

    /// Returns an emitter's particles: the buffer the last recorded step
    /// left them in, which the host imports to draw or read them. Every
    /// buffer it gives is undefined until the simulation's first step is
    /// recorded and its frame has run, which writes them all.
    ///
    /// @param sim           The simulation.
    /// @param emitter       The emitter's index in its effect.
    /// @param particlesOut  Receives the buffers; zeroed on failure.
    /// @return `mvfx_success`; `mvfx_errorInvalid` for a NULL argument or an
    ///         emitter out of range.
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxGpuSim_GetParticles(const mvfxGpuSim* sim,
                                                                   int32_t emitter,
                                                                   mvfxGpuParticles* particlesOut);

    /// Maps an emitter's statistics record, read back from its buffer any
    /// frames after its step, to its bounds in the world as
    /// mvfxInstance_GetBounds gives the CPU path's: its fixed box through
    /// the instance's transform at that step; else empty with no
    /// particles, or the box of its places at that step's end grown by the
    /// largest size any can have, through the map to the world at that
    /// step, joined by a ribbon's pinned head where it shows. The record
    /// holds that step's map and head, so a late read is exact for its
    /// step.
    ///
    /// @param sim        The simulation.
    /// @param emitter    The emitter's index in its effect.
    /// @param record     The record, MVFX_GPU_STATISTICS_WORDS words.
    /// @param boundsOut  Receives the bounds; empty on failure.
    /// @return `mvfx_success`; `mvfx_errorInvalid` for a NULL argument or
    ///         an emitter out of range.
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxGpuSim_GetBounds(const mvfxGpuSim* sim,
                                                                int32_t emitter,
                                                                const uint32_t* record,
                                                                mvfxBounds* boundsOut);

#ifdef __cplusplus
}
#endif

#endif
