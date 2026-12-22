"""Reviewed hook subscriptions reuse the profile's existing event dispatchers."""
import re
from .formats import require
from .pipeline import ROOT, config, document

SITES = 'profiles/opxy-1.2.1/hooks.json'


def sites():
    entries = document(ROOT / SITES)['hooks']
    profile = config()
    for name, spec in entries.items():
        matches = [{'symbol': p['symbol'], 'expect': p['before']} for p in profile['patches']
                   if p.get('service') == 'extensions' and p.get('kind') == 'hook'
                   and spec['event'] in p.get('events', [])]
        require(matches and matches == spec['dispatchers'] and spec['composition'] == 'extension-order',
                f'Hook {name} no longer matches its reviewed profile dispatchers')
    return entries


def subscriptions(items):
    require(isinstance(items, list), 'hooks must be a list')
    if not items:
        return ()
    known, used, result = sites(), set(), []
    for pair in items:
        require(isinstance(pair, dict) and set(pair) == {'site', 'to'} and isinstance(pair['site'], str)
                and pair['site'] in known and isinstance(pair['to'], str)
                and re.fullmatch(r'[A-Za-z_]\w{0,79}', pair['to'], re.ASCII), 'Unknown or malformed hook subscription')
        spec = known[pair['site']]
        require(spec['event'] not in used, f'Duplicate hook subscription {pair["site"]}')
        used.add(spec['event'])
        result.append((spec['event'], spec['signature'], pair['to']))
    return tuple(result)


def bindings(name, hooks, *, extend=True):
    """Connect type-checked callbacks to the existing trampoline, once per subscriber."""
    base = f'opxy::extensions::{name}::hooks' if extend else 'opxy::extensions::Hooks{}'
    lines = []
    for event, signature, callback in hooks:
        if extend:
            lines.append(f'static_assert({base}.{event} == nullptr, "Duplicate {event} subscription");')
        target = f'opxy::extensions::{name}::{callback}' if extend else f'::{callback}'
        base += f'.with_{event}(static_cast<opxy::extensions::{signature}>(&{target}))'
    lines.append(f'namespace {{ constexpr auto subscribed_hooks = {base}; }}')
    return '\n'.join(lines) + '\n'
