# Provenance of the published keyboard effects

## Respiration.keys-fx

- **Author and licence**: Paul Woisard, CC-BY-SA-4.0 (project default).
- **Content**: colours and timing only (format version 1, no picture): two keyframes (`#101018` to `#c8ffc8`, 1.5 s each, 3 s in a loop) and one rule, a red ripple (`#e53935`) on each key press. Supplied by the owner on 5 December 2026. It is a different effect from the built-in "Breathing".

## OnTheBeach.keys-fx

- **Author and licence**: Paul Woisard, CC-BY-SA-4.0 (project default).
- **Content**: four SVG textures (`beach-phase-1` to `beach-phase-4`, 1000 × 300 px, generic shapes: sea, foam and sand seen from above; no text, no existing character, mark or logo, no real person) and four keyframes of two seconds that fade into each other, 8 seconds in a loop.
- **How the pictures were made**: generated with ChatGPT (model version not recorded) from the prompt below, supplied by the owner on 5 December 2026 (date of generation not recorded). The owner packed them into a `.keys-fx` file with Bosun; the owner's working file was named "Beach_V3_Dore".
- **Prompt** (French, as given to the tool):

```text
Génère quatre fichiers SVG représentant une plage vue du dessus, destinés à animer l'éclairage RGB d'un clavier avec GalleonCore.
Direction artistique :

* Mer bleu océan profond (`#064B91`) dans la partie supérieure.
* Sable doré (`#D49A32`) dans la partie inférieure.
* Écume blanche pure (`#FFFFFF`) à la frontière entre la mer et le sable.
* Écume épaisse, naturelle et irrégulière, avec des ouvertures bleues de différentes tailles et des zones entièrement blanches.
* Courbes organiques évoquant le mouvement naturel des vagues.

Les quatre phases :

1. Reflux : la mer est en retrait, laissant une grande surface de sable visible.
2. Montée : la vague avance progressivement sur le sable.
3. Pleine vague : la mer atteint son avancée maximale, avec une écume particulièrement importante.
4. Retrait : la vague commence à reculer vers sa position initiale.

Les quatre images doivent former une boucle cohérente permettant de simuler le flux et le reflux de la mer par interpolation progressive des couleurs.
Contraintes techniques :

* Exactement quatre fichiers SVG statiques.
* Dimensions : 1 000 × 300 pixels.
* Graphismes entièrement vectoriels, simples et contrastés.
* Aucun script, aucune animation intégrée, aucune image matricielle ni ressource externe.
* Éviter les détails trop fins, car les couleurs seront reproduites par les LED individuelles des touches du clavier.
* Poids cumulé des quatre SVG strictement inférieur à 128 Kio.
* Fournir les quatre fichiers numérotés dans une archive ZIP.

Nom du thème : Beach.
```
