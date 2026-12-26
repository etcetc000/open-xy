import {graphicsForMachine, hasScreen} from './core.mjs';

const valid = mode => mode === 'grayscale' || mode === 'colorful';
// A machine whose own look the builder sets: its own screen, linked into the OS. One in its own file
// (core.hasScreen) takes the look chosen for all, in its preview alone: its file installs its own screen.
const custom = machine => Boolean(machine.artwork) && !machine.loadable;

// Appearance choices outlive the current selection; only selected custom screens
// contribute to the checkbox, summary and packaged overrides.
export function createGraphicsConfiguration() {
  let graphics = 'colorful';
  const graphicsOverrides = {};
  const modeFor = machine => graphicsForMachine(machine, {graphics, graphicsOverrides});
  return {
    modeFor,
    summary(machines) {
      const own = machines.filter(hasScreen);
      return {enabled:own.some(machine => modeFor(machine) === 'grayscale'),
        customized:own.filter(custom).filter(machine => Object.hasOwn(graphicsOverrides, machine.id)).length};
    },
    setMachine(machine, mode) {
      if (!custom(machine) || !valid(mode)) return false;
      const before = graphicsOverrides[machine.id];
      if (mode === graphics) delete graphicsOverrides[machine.id]; else graphicsOverrides[machine.id] = mode;
      return before !== graphicsOverrides[machine.id];
    },
    setAll(machines, mode) {
      const own = machines.filter(hasScreen);
      if (!valid(mode) || !own.length) return false;
      let changed = graphics !== mode;
      graphics = mode;
      for (const machine of own) {
        if (Object.hasOwn(graphicsOverrides, machine.id)) { delete graphicsOverrides[machine.id]; changed = true; }
      }
      return changed;
    },
    // The looks a recovered OS was built in (recoverFirmware's graphics, {machine ID: mode}) for the machines whose
    // grayscale design has its own units (grayscaleCode): each of those is set to its mode, so the next build is that
    // OS. Every other choice stays as it is, the switch for all machines included. Returns whether a choice changed.
    recovered(machines, looks) {
      if (!looks || typeof looks !== 'object') return false;
      let changed = false;
      for (const machine of machines.filter(machine => machine.grayscaleCode === true && Object.hasOwn(looks, machine.id)))
        if (modeFor(machine) !== looks[machine.id]) changed = this.setMachine(machine, looks[machine.id]) || changed;
      return changed;
    },
    settings(machines) {
      const overrides = Object.fromEntries(machines.filter(machine => custom(machine) && Object.hasOwn(graphicsOverrides, machine.id))
        .map(machine => [machine.id, graphicsOverrides[machine.id]]));
      return {graphics, ...(Object.keys(overrides).length ? {graphicsOverrides:overrides} : {})};
    },
  };
}
