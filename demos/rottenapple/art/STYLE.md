# How the art of Rotten Apple should look

The pictures come from an image model, and one can see that in most pictures of that kind. These
are the rules that keep it out of this game. `check.py` measures those that can be measured.

## What gives it away, and what to do instead

| Gives it away | Instead |
|---|---|
| Detail everywhere, in the same density | Detail where one should look: faces, hands, signs. Around them it is calm, but not empty: a wall has bricks, in rows, with two or three tones that are close to each other |
| Scribbles where there should be writing | One piece of graffiti for a block, and it is a word. Signs are words |
| Shapes in windows that are no things | Few things that one can name: three washing machines, two guitars |
| Specks: pixels of a color that no neighbor has | Clusters. A lone pixel is a light in an eye, and nothing else. The pavement is the exception: concrete has a grain, and without it one sees the steps of the light |
| Light that fades softly, and hundreds of shades of it | Light in steps with an edge, from one set of colors for all shops and one for all walls |
| Everything equally bright | One thing at a time: the shops and their signs shine, the houses above them are dark, and people stand out from both |
| A person who looks different in every move | All poses of a person on as few canvases as possible, drawn in one go |
| The same smile in every picture | A face shows what happens: who is hit shouts, who is held grits their teeth |
| Faces, buckles and folds that change in every picture of a loop | A loop is drawn in one go, from a clean drawing with 15 colors. Then its details stay |
| A body in slabs: head, chest and legs move one after the other, each as a whole | Chest, arms and knees are drawn again for each step. A drawing that is cut up and moved looks like a screen that is too slow |
| Pixels of different sizes | A drawing is made in the size that it has in the game. Nothing gets resized, and only turned by quarters |
| White, gray or blue pixels around a figure | The outline is dark everywhere, and nothing is left of the background that the drawing had |

## How to ask for a drawing

- Say what is there and what is not: "clean walls, only one house has one graffiti piece that reads
  KING". Never "dense detail": then it comes.
- Describe shapes, not texture: "big clear shapes of light and shadow in three steps", "bricks only
  hinted at in a few corners", "restrained contrast", "no speckles".
- Give it the layout: `input_image` has the poses, sizes and places, `strength` is 0.45 for people
  and 0.55 for things. More than that, and it invents other poses.
- Give it the look: `reference_images` has the same person from a canvas that is good already.
- Put 6 to 27 pictures on one canvas of 512x512. That is cheaper, and they fit to each other.
- For a loop take an animation style, and begin with the finished sprite in its 15 colors. Say what
  stays: "both feet stay on the ground, face does not change".
- Put a plain green background behind a loop, not gray or white. Clothes and hats have these colors,
  and then they get holes. White clothes get them even so: the nurse had to wear light blue.
- What will be dark in the game, like the floor of the train, is drawn in pure grays. A trace of green or
  purple that nobody sees in bright light becomes a patch of color in weak light.
- The street is drawn at night, with the light of its shops. People and things are drawn in even
  light, because the game lights them.
- A flat area stays flat, whatever the prompt says. For bricks on a wall put rows of bricks into the
  input image, and let the model paint them over with a strength of 0.4.
