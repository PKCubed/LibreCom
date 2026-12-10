<!doctype html>
<html lang="en">
    <head>
        <meta charset="utf-8">
        <meta name="viewport" content="width=device-width, initial-scale=1">
        <title>LibreCom Hub Hello World</title>
        @vite(['resources/css/app.css', 'resources/js/app.js'])
    </head>
    <body class="min-h-screen bg-slate-100 text-slate-900">
        <main class="mx-auto max-w-xl px-6 py-16">
            <h1 class="text-3xl font-semibold">LibreCom Hub Hello World</h1>
            <div id="hub-hello" class="mt-6" data-greeting="{{ $greeting }}">{{ $greeting }}</div>
        </main>
    </body>
</html>
