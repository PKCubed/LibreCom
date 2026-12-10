<?php

use Illuminate\Support\Facades\Route;

Route::get('/', function () {
    return view('welcome');
});

Route::view('/hello-world', 'hello-world', [
    'greeting' => 'Hello from LibreCom!',
]);
